
#include "circular_buffer.h"

void circular_buffer::put(double item_in, double time_in)
{
	indx = (indx + 1 == size_) ? 0 : indx + 1;
	nele = nele + 1;
	//
	item_out = isFilled() ? buf_[indx] : 0.0;
	//
	buf_[indx] = item_in;
	//
	// running statistics (no loop needed for the sum, the min/max are only
	// rescanned when the element that carried them is overwritten)
	sum_ = sum_ + item_in - item_out;
	//
	if (bMinMax_){
		if (item_in > max_) {
			max_ = item_in;
			maxIndex = indx;
		} else if (item_out == max_) {
			find_max();
		}
		//
		if (item_in < min_){
			min_ = item_in;
			minIndex = indx;
		} else if (item_out == min_)
		{
			find_min();
		}
	}

	if (bTime_ && time_ != NULL)
		time_[indx] = time_in;
}


void circular_buffer::find_max(void)
{
	maxIndex = 0;
	max_ = buf_[0];
	for (int i = 1; i < size_; i++)
	{
		if (buf_[i] > max_)
		{
			max_ = buf_[i];
			maxIndex = i;
		}
	}
}


void circular_buffer::find_min(void)
{
	minIndex = 0;
	min_ = buf_[0];
	for (int i = 1; i < size_; i++)
	{
		if (buf_[i] < min_)
		{
			min_ = buf_[i];
			minIndex = i;
		}
	}
}


double circular_buffer::stdev(void)
{
	int nVal = NVAL();
	if (nVal < 1) return 0.0;
	// sum of squares, mean computed once (the old version called mean() twice
	// per element, which is O(n) inside an O(n) loop)
	double avg = sum_ / (double)nVal;
	double ss2 = 0.0;
	for (int i = 0; i < nVal; i++)
	{
		double d = buf_[i] - avg;
		ss2 += d * d;
	}
	return sqrt(ss2 / (double)nVal);
}

double circular_buffer::skewness(void)
{
	/*
	           1           x_i-x_avg
	SKEWNESS= ---  Sum (  ----------- )^3
	           N                s
	*/
	int nVal = NVAL();
	if (nVal < 1) return 0.0;
	double avg = AVG();
	double dev = DEV();
	if (dev <= 0.0) return 0.0;
	double sum3 = 0.0;
	for (int i = 0; i < nVal; i++)
	{
		double z = (buf_[i] - avg) / dev;
		sum3 += z * z * z;
	}
	return sum3 / (double)nVal;
}

double circular_buffer::kurtosis(void)
{
	/*
			1            x_i-x_avg
	KURTOSIS=  ---  Sum (  ------------ )^4
	           N	            s
	*/
	int nVal = NVAL();
	if (nVal < 1) return 0.0;
	double avg = AVG();
	double dev = DEV();          // BUGFIX: was declared as 0.0 and never assigned
	if (dev <= 0.0) return 0.0;
	double sum4 = 0.0;
	for (int i = 0; i < nVal; i++)
	{
		double z = (buf_[i] - avg) / dev;
		sum4 += z * z * z * z;
	}
	return sum4 / (double)nVal;
}
