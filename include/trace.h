#pragma once

#include "circular_buffer.h"

// ---------------------------------------------------------------------------
// One well: raw distance plus the derived signals used for peak detection.
//
// Signal chain (see trace::put):
//
//   raw distance [px] --> lowPass (3 sample moving average)
//                          +--> fastTrace (0.33 s)  peak search
//                          +--> slowTrace (10 s)    baseline, range, threshold
//                          +--> noise (squared deviation, sigma for the threshold)
//
// Peak detection (trace::findPeak): a contraction *shortens* the distance, so a
// peak is a local *minimum* of fastTrace.  It is accepted when the drop below
// slowTrace.MAX() exceeds max(peakThresh * range, noiseThresh * sigma) and no
// peak was accepted within half the fast window (refractory period).
//
// Units: the raw distance is in pixel (the value that is written to the .csv
// file).  A failed measurement is represented by 0.0 in the raw trace (the
// external parser relies on numeric values only) but is flagged as invalid so
// it never reaches the filtered traces, the noise estimate or the peak finder.
// ---------------------------------------------------------------------------
class trace {
public:
	//fastTrace*fps, slowTrace*fps, allTrace*fps, lowPass, nPeak
	trace() :
		fastTrace(15, true, true),           // Time required for peak
		slowTrace(151, true, false, true),   // Time required for peak
		noise(21, false, false),
		lowPass(3, false, true),             // Time required for centerTime
		rawTrace(3600, false, true),         //include stats
		peakRel(11, true, true),
		peakAbs(11, true, true)
	{
		slowTrace.name = "SlowTrace";
	};

	virtual ~trace() {
		//destructor here
	};

	void resize(int i, int j, int k, int l, int m){
		fastTrace.resize(i);
		noise.resize(j);
		slowTrace.resize(j);
		rawTrace.resize(k);
		lowPass.resize(l);
		peakRel.resize(m);
		peakAbs.resize(m);
		peakRR.resize(m);
	};

	void reset() {
		fastTrace.reset();
		noise.reset();
		slowTrace.reset();
		rawTrace.reset();
		lowPass.reset();
		lowPass.initialize();
		peakRel.reset();
		peakAbs.reset();
		peakRR.reset();
		nInvalid = 0;
		nFrame = 0;
		nPeakFrame = 0;
	};

	void initialize() {
		fastTrace.initialize();
		noise.initialize();
		slowTrace.initialize();
		rawTrace.initialize();
		lowPass.initialize();
		peakRel.initialize();
		peakAbs.initialize();
		peakRR.initialize();
		nInvalid = 0;
	};

	// valid == false: failed measurement.  The raw value (0.0) is stored so that
	// the .csv stays numeric, but the sample is excluded from all derived
	// signals and from the peak detection.
	void put(double val_ , double time_, bool valid = true);

	double   getBaseline() { return (slowTrace.NVAL() > 0) ? slowTrace.MAX() : 0.0; };
	//
	double   getPeak()     { return peakRel.get(); };      // last peak height, fraction of baseline
	long int getPeakN()    { return peakRel.NELE();};
	double   getPeakAvg()  { return peakRel.AVG(); };       // mean peak height, fraction of baseline
	double   getPeakDev()  { return peakRel.DEV(); };
	double   getPeakSkew() { return peakRel.skewness(); };
	double   getPeakKurt() { return peakRel.kurtosis(); };
	double   getPeakMin()  { return peakRel.MIN(); };
	double   getPeakMax()  { return peakRel.MAX(); };

	double   getRR()       { return peakRR.get(); };  //get the last RR value
	double   getRRAvg()    { return peakRR.AVG(); };
	double   getRRDev()    { return peakRR.DEV(); };
	double   getRRSkew()   { return peakRR.skewness(); };
	double   getRRKurt()   { return peakRR.kurtosis(); };
	double   getRRMin()    { return peakRR.MIN(); };
	double   getRRMax()    { return peakRR.MAX(); };

	double*  getCutOffPtr()   { return &cutOff; }

	double   getDistance(int iIn){ return rawTrace.getAt(iIn); }
	double   getNoiseAvg() { return noise.AVG(); }               // variance in px^2
	double   getNoiseStd() { return sqrt(getNoiseAvg()); }        // sigma in px
	// SNR in dB: mean peak amplitude (px) / noise sigma (px)
	double   getSNR() {
		double a = getPeakAvg() * getBaseline();   // px
		double n = getNoiseStd();                  // px
		if (a <= 0.0 || n <= 0.0) return 0.0;
		return 20.0 * log10(a / n);
	}

	// number of failed measurements in this trace (dist == 0.0)
	long int getFailN()    { return nInvalid; };

	double   getTraceMin()  { return rawTrace.MIN(); };
	double   getTraceMax()  { return rawTrace.MAX(); };
	double   getTraceAvg()  { return rawTrace.AVG(); };
	double   getTraceDev()  { return rawTrace.DEV(); };
	double   getTraceSkew() { return rawTrace.skewness(); };
	double   getTraceKurt() { return rawTrace.kurtosis(); };

	double   slowTraceAVG() { return slowTrace.AVG(); }

	bool findPeak();
	int id = 0;    //for identification
	//
	circular_buffer  fastTrace;      //holds low_pass filtered distance and time
	circular_buffer  slowTrace;      //holds low_pass filtered distance
	circular_buffer  noise;
	circular_buffer  lowPass;        //holds raw data and time
	circular_buffer  rawTrace;       //holds raw data
	//
	circular_buffer  peakRel;        //holds Peak Height as % of Baseline and Frame Number
	circular_buffer  peakAbs;        //holds absolute Peak Height and time e.g. for Plotting
	circular_buffer  peakRR;         //holds Peak-Peak distance
	//
	double peakCut = 0.0;
	double noiseCut = 0.0;
	double cutOff = 0.0;      // Absolute cutOff, slowTrace.Max - max(peakThresh,noiseThresh)
	double peakThresh = 0.5;
	double noiseThresh = 6.0;
	long int nInvalid = 0;    // failed measurements (dist == 0.0)
	long int nFrame = 0;      // number of samples put()
	long int nPeakFrame = 0;  // sample index of the last accepted peak

private:
	double dPeakHeight = 0.0;
	double dPeakTime   = 0.0;
	double runMax      = 0.0;
	double runMin      = 0.0;
};
