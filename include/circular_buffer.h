
#pragma once

#include <stdlib.h>     // NULL
#include <math.h>       // HUGE_VAL, sqrt
#include <string>       // std::string  (keeps this class free of MFC/ATL so it can be unit tested)

// ---------------------------------------------------------------------------
// Fixed length ring buffer for one signal (e.g. one distance trace of one well)
// with running sum / min / max / mean / std-dev and an optional parallel time
// buffer.
//
// NOT thread safe.  The writer (acquisition) and the readers (plotting, file
// output) have to be serialised by the owner.
//
// The buffer length is forced to an odd number so that centerIndex() is
// unambiguous.
// ---------------------------------------------------------------------------
class circular_buffer {
public:

	explicit circular_buffer(int size = 5, bool bMinMax = true, bool bTime = false, bool bStats = false) {
		bMinMax_ = bMinMax;
		bTime_ = bTime;
		bStats_ = bStats;
		resize(size);
	}

	virtual ~circular_buffer() { free(); }

	void free() {
		delete[] buf_;  buf_ = NULL;
		delete[] time_; time_ = NULL;
		size_ = 0;
	}

	void reset() {
		nele = 0;
		indx = -1;
		sum_ = 0.0;
		min_ = HUGE_VAL;
		max_ = -HUGE_VAL;
		minIndex = -1;
		maxIndex = -1;
	}

	void resize(int newSize) {
		free();
		if (newSize < 1) newSize = 1;
		// odd buffer length -> unique centre
		size_ = (newSize % 2) == 0 ? newSize + 1 : newSize;
		buf_ = new double[size_];
		time_ = (bTime_) ? new double[size_] : NULL;
		initializeArray(buf_, 0.0);
		if (time_ != NULL) initializeArray(time_, 0.0);
		reset();
	}

	void initializeArray(double* pArr, double dIn = 0.0) {
		if (pArr == NULL) return;
		for (int i = 0; i < size_; ++i)
			pArr[i] = dIn;
	}

	void initialize(double dIn = 0.0) {
		initializeArray(buf_, dIn);
		if (bTime_) initializeArray(time_, dIn);
		reset();
	}

	// Stores one sample.  item_in must always be a finite number; a failed
	// measurement is signalled by the caller through trace::put(...,false) so
	// that it never reaches the statistics of the derived buffers.
	void     put  (double item_in, double time_in = 0.0);

	double   get()            { return (nele > 0) ? buf_[indx] : 0.0; };
	double   getLast()        { return (nele > 0) ? buf_[indx] : 0.0; };
	double   getFirst()       { return buf_[isFilled() ? (indx + 1) % size_ : 0]; };

	// iIn samples back from the newest sample: getAt(0) == newest
	double   getAt(int iIn)   {
		if (size_ < 1 || nele < 1) return 0.0;
		if (iIn < 0) iIn = 0;
		if (iIn >= size_) iIn = size_ - 1;
		return buf_[(indx - iIn + size_) % size_];
	};
	int      firstEle()       { return isFilled() ? (indx + 1) % size_ : 0; };
	bool     isFilled()       { return (nele >= size_); };
	double   getEle(int iIn)  { return buf_[iIn % size_]; };
	double * getPtr()         { return &(buf_[indx]); };
	bool     isMin()          { return centerIndex() == minIndex; };
	bool     isMax()          { return centerIndex() == maxIndex; };
	int      index()          { return indx; };
	double   center()         { return buf_[centerIndex()]; };
	// while the buffer is not yet filled the newest sample is its centre,
	// this avoids plotting / detecting against the zero initialised slots.
	int      centerIndex()    {
		if (nele < 1) return 0;
		if (!isFilled()) return (indx < 0) ? 0 : indx;
		return (indx + (size_ + 1) / 2) % size_;
	};
	int      centerNum()      { return (nele < 1) ? 0 : (isFilled() ? nele - (size_ + 1) / 2 : nele - 1); };
	double   centerTime()     { return (bTime_ && time_ != NULL) ? time_[centerIndex()] : 0.0; };
	double*  centerTimePtr()  { return (bTime_ && time_ != NULL) ? &(time_[centerIndex()]) : NULL; };
	double*  centerPtr()      { return &(buf_[centerIndex()]); };
	double   getTime()        { return (bTime_ && time_ != NULL && nele > 0) ? time_[indx] : 0.0; };
	double*  getTimePtr()     { return (bTime_ && time_ != NULL) ? &(time_[indx]) : NULL; };

	double read_back(int i)   { return buf_[num2indx(nele - i)]; };

	int     size(void)        { return size_; };
	bool    bMinMax(void)     { return bMinMax_; }
	bool    bStats(void)      { return bStats_; }
	double  AVG(void)         { return (NVAL() > 0) ? sum_ / (double)NVAL() : 0.0; };   // alias to mean
	double  DEV(void)         { return stdev(); };                                     // alias to stdev
	double  MIN(void)         { return min_; };
	double* minPtr(void)      { return &min_; };
	double  MAX(void)         { return max_; };
	double* maxPtr(void)      { return &max_; };
	double  range(void)       { return (min_ == HUGE_VAL) ? 0.0 : (max_ - min_); };

	int     NELE(void)        { return nele; };                                     // all elements ever entered
	int     NVAL(void)        { return (nele > size_) ? size_ : nele; };             // number of valid elements
	double  sum(void)         { return sum_; };
	double  mean(void)        { return AVG(); };
	int     num2indx(int num) { return (num >= size_) ? num % size_ : num; };
	double  stdev(void);
	double  item_out;
	void    find_max(void);
	void    find_min(void);
	double  rms() { double xi = center() - mean();  return xi * xi; };
	double  skewness();
	double  kurtosis();

	int     size_ = 0;      // number of elements if buffer

	double * buf_ = NULL;
	double * time_ = NULL;

	int     nele = 0;
	double  min_ =  HUGE_VAL;
	double  max_ = -HUGE_VAL;

	std::string name = "cbuf";
	int      num =  0;

private:

	double  sum_  = 0;
	int     indx  = -1;
	int     maxIndex = -1; //index of the maximum value
	int     minIndex = -1; //index of the minimum value

	bool bMinMax_ = true;
	bool bStats_  = true;
	bool bTime_   = false;
};
