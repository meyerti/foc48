// ---------------------------------------------------------------------------
// Unit tests for the analysis core (ring buffer + trace + peak detection).
//
// These classes are free of MFC/ATL, so they can be built and run without
// Visual Studio / pylon:
//
//   g++ -std=c++17 -O2 -I../include test_core.cpp ../source/trace.cpp ^
//       ../source/circular_buffer.cpp -o test_core.exe
//
// ---------------------------------------------------------------------------
#include <cstdio>
#include <cmath>

#include "circular_buffer.h"
#include "trace.h"

static int g_fail = 0;
static int g_pass = 0;

static void check(bool ok, const char* what, double got = 0.0, double want = 0.0)
{
	if (ok) { g_pass++; return; }
	g_fail++;
	printf("FAIL: %s (got %g, want %g)\n", what, got, want);
}

static void checkNear(double got, double want, double tol, const char* what)
{
	bool ok = (std::fabs(got - want) <= tol);
	if (!ok) { g_fail++; printf("FAIL: %s (got %.6f, want %.6f +- %g)\n", what, got, want, tol); }
	else g_pass++;
}

// ---------------------------------------------------------------------------
// 1. ring buffer semantics
// ---------------------------------------------------------------------------
static void testRingBuffer()
{
	circular_buffer cb(5, true, true, false);
	check(cb.size() == 5, "odd buffer keeps size 5", cb.size(), 5);

	for (int i = 1; i <= 10; i++) cb.put((double)i, i * 0.1);

	check(cb.NELE() == 10, "NELE", cb.NELE(), 10);
	check(cb.NVAL() == 5, "NVAL", cb.NVAL(), 5);
	checkNear(cb.getLast(), 10.0, 0.0, "getLast");
	checkNear(cb.getFirst(), 6.0, 0.0, "getFirst");
	checkNear(cb.getAt(0), 10.0, 0.0, "getAt(0) newest");
	checkNear(cb.getAt(4), 6.0, 0.0, "getAt(4) oldest");
	checkNear(cb.AVG(), 8.0, 1e-12, "AVG of 6..10");
	checkNear(cb.MIN(), 6.0, 1e-12, "MIN of 6..10");
	checkNear(cb.MAX(), 10.0, 1e-12, "MAX of 6..10");
	checkNear(cb.range(), 4.0, 1e-12, "range");
	// time buffer moves with the values
	checkNear(cb.getTime(), 1.0, 1e-9, "time of newest");

	// even sizes are made odd
	circular_buffer cb2(6);
	check(cb2.size() == 7, "even buffer size is oddified", cb2.size(), 7);

	// partially filled: centre is the newest sample (no phantom zeros)
	circular_buffer cb3(9, true, true, false);
	cb3.put(42.0, 1.0);
	checkNear(cb3.center(), 42.0, 0.0, "centre of a 1 sample buffer");
	checkNear(cb3.centerTime(), 1.0, 0.0, "centre time of a 1 sample buffer");
	check(cb3.NVAL() == 1, "NVAL partial", cb3.NVAL(), 1);

	// empty buffer must not divide by zero
	circular_buffer cb4(5);
	checkNear(cb4.AVG(), 0.0, 0.0, "AVG of empty buffer");
	checkNear(cb4.range(), 0.0, 0.0, "range of empty buffer");
}

// ---------------------------------------------------------------------------
// 2. statistics (the old kurtosis divided by an uninitialised 0.0)
// ---------------------------------------------------------------------------
static void testStatistics()
{
	circular_buffer cb(9, true, false, true);
	double v[5] = { 1, 2, 3, 4, 5 };
	for (int i = 0; i < 5; i++) cb.put(v[i]);

	checkNear(cb.AVG(), 3.0, 1e-12, "mean");
	checkNear(cb.DEV(), std::sqrt(2.0), 1e-9, "population sigma");
	checkNear(cb.skewness(), 0.0, 1e-9, "skewness of a symmetric set");
	// sum(((x-3)/sqrt(2))^4)/5 = (4 + 0.25 + 0 + 0.25 + 4)/5 = 1.7
	checkNear(cb.kurtosis(), 1.7, 1e-9, "kurtosis");
	check(std::isfinite(cb.kurtosis()), "kurtosis is finite");

	// constant signal: sigma == 0 -> skew/kurt must be 0, not inf/nan
	circular_buffer cc(5, true, false, true);
	for (int i = 0; i < 5; i++) cc.put(7.0);
	check(std::isfinite(cc.kurtosis()), "kurtosis of constant signal is finite", cc.kurtosis(), 0.0);
	checkNear(cc.kurtosis(), 0.0, 0.0, "kurtosis of constant signal");
	checkNear(cc.skewness(), 0.0, 0.0, "skewness of constant signal");
}

// ---------------------------------------------------------------------------
// 3. peak detection on a synthetic twitch train
// ---------------------------------------------------------------------------
static void feed(trace& t, double v, double time, bool valid = true)
{
	t.put(v, time, valid);
}

static void testPeaks()
{
	const double fps = 50.0;
	const double baseline = 130.0;
	const double depth = 8.0;
	const int    period = 100;          // 2 s
	const int    width = 20;            // 0.4 s contraction

	trace t;
	t.resize((int)(0.33 * fps), (int)(10 * fps), (int)(60 * fps), 3, 11);
	t.peakThresh = 0.3;
	t.noiseThresh = 6.0;
	t.initialize();

	int nExpected = 0;
	for (int i = 0; i < 600; i++) {          // 12 s
		int phase = i % period;
		double v = baseline;
		if (phase < width / 2)                       // descending flank
			v = baseline - depth * (phase + 1) / (width / 2);
		else if (phase < width)                      // ascending flank
			v = baseline - depth * (width - phase) / (width / 2);
		feed(t, v, i / fps);
		t.findPeak();
		if (phase == width - 1) nExpected++;
	}

	check(t.getPeakN() >= (long)nExpected - 1, "peaks found", (double)t.getPeakN(), (double)nExpected);
	check(t.getPeakN() <= (long)nExpected + 1, "no duplicated peaks", (double)t.getPeakN(), (double)nExpected);
	check(t.getRRMin() > 0.5, "no zero RR (first RR must not be stored)", t.getRRMin(), 1.9);
	checkNear(t.getPeakAvg(), depth / baseline, 0.15, "relative peak height");
	check(std::isfinite(t.getSNR()), "SNR is finite", t.getSNR(), 0.0);
	check(t.getFailN() == 0, "no failed samples", (double)t.getFailN(), 0.0);
	// the absolute peak marker is the value at the peak, not above the baseline
	check(t.peakAbs.getLast() < baseline, "peakAbs below the baseline", t.peakAbs.getLast(), baseline);
}

// ---------------------------------------------------------------------------
// 4. failed measurements (dist == 0) must not create phantom contractions
// ---------------------------------------------------------------------------
static void testInvalidSamples()
{
	const double fps = 50.0;
	const double baseline = 130.0;

	trace t;
	t.resize((int)(0.33 * fps), (int)(10 * fps), (int)(60 * fps), 3, 11);
	t.peakThresh = 0.3;
	t.initialize();

	// 6 s of a stable distance, then 40 invalid frames (dist == 0.0)
	for (int i = 0; i < 300; i++) { feed(t, baseline, i / fps); t.findPeak(); }
	long nBefore = t.getPeakN();

	for (int i = 300; i < 340; i++) { feed(t, 0.0, i / fps, false); t.findPeak(); }

	check(t.getFailN() == 40, "failed samples counted", (double)t.getFailN(), 40);
	check(t.getPeakN() == nBefore, "no peak from a failed measurement",
		(double)t.getPeakN(), (double)nBefore);
	// the raw trace keeps every sample (the .csv stays aligned with the time base)
	check(t.rawTrace.NELE() == 340, "raw samples written", (double)t.rawTrace.NELE(), 340);
	check(t.lowPass.NELE() == 300, "invalid samples filtered out", (double)t.lowPass.NELE(), 300);
}

int main()
{
	testRingBuffer();
	testStatistics();
	testPeaks();
	testInvalidSamples();

	printf("\n%d passed, %d failed\n", g_pass, g_fail);
	return (g_fail == 0) ? 0 : 1;
}
