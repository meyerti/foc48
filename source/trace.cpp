
#include "trace.h"
#include <algorithm>   // std::max

void trace::put(double val_, double time_, bool valid)
{
	// rawTrace always receives a sample, so the number of rows in the .csv is
	// always equal to the number of time stamps.  0.0 marks a failed
	// measurement and is never used for the derived signals.
	rawTrace.put(val_);
	nFrame++;
	if (!valid) { nInvalid++; return; }
	//
	lowPass.put(val_, time_);
	//
	// For peak finding the low pass filtered values are used
	double xm = lowPass.mean();
	fastTrace.put(xm, lowPass.centerTime());
	slowTrace.put(xm);
	//
	double xi = val_ - lowPass.AVG();
	noise.put(xi * xi);
	//
	// first filter for peak height versus MAX/MIN * threashold
	peakCut  = (slowTrace.MAX() - slowTrace.MIN()) * peakThresh;
	// AVG of the squared deviations -> sigma
	noiseCut = sqrt(noise.AVG()) * noiseThresh;
	cutOff   = slowTrace.MAX() - std::max(peakCut, noiseCut);
}

bool trace::findPeak()
{
	// The centre of fastTrace is only a real measurement once the buffer has
	// been filled.  Without this guard the zero initialised slots produced
	// phantom peaks during the first ~0.3 s of every measurement.
	if (fastTrace.NVAL() < fastTrace.size()) return false;

	if (!fastTrace.isMin()) return false;

	// refractory period: no two peaks within half the fast window.  This
	// rejects the double detection that a flat trough or noise causes when the
	// minimum index is recomputed after an eviction.
	if (nPeakFrame != 0 && (nFrame - nPeakFrame) < (fastTrace.size() / 2 + 1)) return false;

	runMax = slowTrace.MAX();
	runMin = slowTrace.MIN();
	if (runMax <= 0.0) return false;

	dPeakHeight = runMax - fastTrace.center();
	// first filter for peak height versus MAX/MIN * threashold
	peakCut  = (runMax - runMin) * peakThresh;
	// BUGFIX: same definition of the noise threshold as in put() (sigma, not variance)
	noiseCut = sqrt(noise.AVG()) * noiseThresh;

	if (dPeakHeight <= std::max(peakCut, noiseCut)) return false;

	dPeakTime = fastTrace.centerTime();
	// one peak per centre sample, and time must increase monotonically
	if (peakRel.NELE() > 0 && dPeakTime <= peakRel.getTime()) return false;

	bool   bFirst   = (peakRel.NELE() == 0);
	double dPeakRR  = bFirst ? 0.0 : (dPeakTime - peakRel.getTime());

	peakRel.put(dPeakHeight / runMax, dPeakTime);
	// BUGFIX: peakAbs holds the absolute distance at the peak (was runMax+peak
	// height, i.e. 2*runMax - value, which plotted the markers above the trace)
	peakAbs.put(fastTrace.center(), dPeakTime);
	// BUGFIX: the first peak has no predecessor, so no 0 s RR is stored
	if (!bFirst) peakRR.put(dPeakRR);

	nPeakFrame = nFrame;

	return true;
}
