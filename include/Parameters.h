//Parameter Class

//#pragma once

#ifndef PARAMETERS_H
#define PARAMETERS_H

#ifdef _DEBUG
#include "DBG_print.h"
#endif

#include "Xml.h"  // has define for Cstring
#include "tinyxml2.h"
#include "myHelper.h"

#define	MY_HEX_BUF_LEN	12

// ---------------------------------------------------------------------------
// All user parameters of one run.  They are read from / written to a small XML
// file (see read() / write()).
//
// Parameter reference (XML tag -> meaning, unit, typical value):
//
//   bSimulate           simulation mode (reserved)                          0
//   binningFactor       camera binning, 1 = off                             1
//   imgWidth/imgHeight  requested sensor ROI, 0 = full frame               [px]
//   xOffset/yOffset     sensor ROI offset                                  [px]
//   pixThresh           global foreground/background cut                   [0..255]
//   pixUse              fraction of the brightest pixels that forms a pole 0.02..0.05
//   peakThresh          contraction threshold, fraction of the current
//                       10 s range of the trace                            0.6
//   noiseThresh         peak threshold in multiples of sigma               8
//   exposureTime        camera exposure                                    [us]
//   frameRate           requested frame rate                               [Hz]
//   Gain                camera gain                                        [dB]
//   xGrid, yGrid        well pitch on the sensor                           [mm]
//   ratioRows           analysed fraction of the well height               0.4
//   ratioCols           analysed fraction of the well width                0.5
//   duration            measurement length                                 [s]
//   saveTime            part of the trace that is written, <0 = all        [s]
//   interval            pause between measurements                         [h]
//   measurements        number of measurements                             [-]
//   autoSave/autoClose  save / close at the end of a measurement           [0/1]
//   saveVideo, compressVideo, saveTraceStats   output options              [0/1]
//   imageBuffer         frames kept for the video ring                     [-]
//   slowBufferSize, fastBufferSize, peakBufferSize   trace buffers         [-]
//   arduinoPort         COM port of the stimulation board                  4
//   externalTrigger     stimulation triggered by the camera                1
//   uvFlash             camera Line4 drives the UV flash                   1
//   bStimulate, RR      stimulation on / interval                          [ms]
//   ledIntensity        illumination setpoint                              0.5
//   cameraClock         timestamp tick frequency (read from the camera)    [Hz]
//   reverseX/reverseY   mirror the image                                   0
//   colorByTwitch/colorByBase  plot background colour mode                 1 / 0
//   exportPath          root folder of the measurements
//   suffix              appended to the measurement names
//   mySet_mskEHM        saved menu state, hexadecimal
//
// NOTE: the MySQL code was removed.  A separate lightweight parser now reads
// the .csv files produced by this program and pushes them into the results
// database.
// ---------------------------------------------------------------------------
class Parameters
{
public:
	explicit Parameters(){
		mySet_mskEHM = 0;
	};

private:
	bool       bSimulate  = false;
	bool       bReverseX  = false;
	bool       bReverseY  = false;
	bool       bAutoSave  = false;
	bool       bAutoClose = false;

	bool       bColorByTwitch = true;      //turn on for EHM
	bool       bColorByBase   = false;     //turn on for ECT

	bool       bSaveVideo      = false;
	bool       bCompressVideo  = false;
	bool       bSaveTraceStats = false;
	//Controls of Stimulation Board
	bool       bExternalTrigger = true;
	bool       bUvFlash = true;
	bool       bStimulate = false;
	unsigned   rr = 0;

	double      peakThresh = 0.6;
	double      noiseThresh = 8;

	double      gain = 25.0;
	//Dimensions MyrPlate
	int         rows = 8;
	int         cols = 6;
	double      xGrid = 18.0; // wellWidth  in MM;
	double      yGrid =  9.0; // wellHeight in MM;

	// part of Well used to analysis
	double      ratioRows = 0.4;
	double      ratioCols = 0.5;

	unsigned    binningFactor = 1;
	unsigned    pixThresh = 127; // global fg/bg cutoff

	double      pixUse = 0.02;   // as default use 2% of brightest pixels

	double      frameRate = 50.0;
	int64_t     xOffset = 0;
	int64_t     yOffset = 0;
	int64_t     imgWidth = 0;
	int64_t     imgHeight = 0;

	int         exposureTime = 100;
	unsigned    slowBufferSize = 501;
	unsigned    fastBufferSize = 15;
	unsigned    peakBufferSize = 21;
	uint64_t    cameraClock = 1000000000;  //aca4024 has a 1GHz internal Clock
	unsigned    autoSave  = 0;   //auto safe time in Minutes

	int         imageBuffer = 16;  //number of images to be kept in circ buffer for Video / maxNumBuffer

	unsigned	arduinoCOM = 4;

	double      duration = 130;   //in seconds
	double      saveTime = 120;
	double      interval = 1;     //in hours
	int         measurements = 1;

	// NOTE: the database code was removed - a separate lightweight parser reads
	// the .csv files and pushes them into the results database.

	CString outFileVar = L"FOC_OUTFILE";

	CString exportPath = L"C:\\labhub\\FOC48_DATA";
	bool    bExportPathSet = false;

	CString suffix = L"";
	CString expName = L"";
	CString meaName = L"";

	int mySet_mskEHM; // 0x12345678

public:

	int		get_mySet_mskEHM(void){ return mySet_mskEHM; }
	int		GetArduinoCOM(void) { return (int)arduinoCOM; };
	void	SetArduinoCOM(int iIn) { arduinoCOM = (unsigned)iIn; };

	double      ledIntensity = 0.5;

	double  GetLedIntensity(void) { return ledIntensity; };
	void    SetLedIntensity(double dIn) { ledIntensity = dIn; }

	int     GetPixThresh(void) { return (int)pixThresh; };
	void    SetPixThresh(int iIn) { pixThresh = (unsigned)iIn; };

	double  Gain(double   dIn = -1.0) { if (dIn >= 0) gain = dIn;    return gain; };
	int     PixThresh(int   iIn = -1) { if (iIn >= 0) pixThresh = (unsigned)iIn;    return (int)pixThresh; };
	int     RR(int          iIn = -1) { if (iIn >= 0) rr = (unsigned)iIn;    return (int)rr; };
	double  PixUse(double   dIn = -1.0) { if (dIn >= 0) pixUse = dIn;    return pixUse; };
	double  SaveTime(double dIn = -1.0) { if (dIn >= 0) saveTime = dIn;  return saveTime; };
	double  Duration(double dIn = -1.0) { if (dIn >= 0) duration = dIn;   return duration; };
	double  Interval(double dIn = -1.0) { if (dIn >= 0) interval = dIn;   return interval; };
	double  LedIntensity(double dIn = -1.0) { if (dIn >= 0) ledIntensity = dIn;   return ledIntensity; };
	int     Measurements(int iIn = -1) { if (iIn >= 0) measurements = iIn;  return measurements; };
	int     ArduinoCOM(int iIn = -1) { if (iIn >= 0) arduinoCOM = (unsigned)iIn;  return (int)arduinoCOM; };
	bool    ReverseX(int    iIn = -1) { if (iIn >= 0) bReverseX = iIn > 0; return bReverseX; };
	bool    ReverseY(int    iIn = -1) { if (iIn >= 0) bReverseY = iIn > 0; return bReverseY; };
	double  FrameRate(double dIn = -1.0) { if (dIn >= 0) frameRate = dIn;    return frameRate; };
	CString ExportPath(CString sIn = L"") { if (!sIn.IsEmpty()) exportPath = sIn;  return exportPath; };
	bool    ExportPathSet() const { return bExportPathSet; }
	CString Suffix(CString sIn = L"") { if (!sIn.IsEmpty()) suffix = sIn;  return suffix; };
	CString ExpName(CString sIn = L"") { if (!sIn.IsEmpty()) expName = sIn;  return expName; };
	CString MeaName(CString sIn = L"") { if (!sIn.IsEmpty()) meaName = sIn;  return meaName; };

	CString FilePath() { return exportPath + "\\" + ExpName(); };

	bool    UvFlash(int iIn = -1) { if (iIn >= 0) bUvFlash = iIn > 0; return bUvFlash; };
	bool    Stimulate(int iIn = -1) { if (iIn >= 0) bStimulate = iIn > 0; return bStimulate; };
	bool    ExternalTrigger(int iIn = -1) { if (iIn >= 0) bExternalTrigger = iIn > 0; return bExternalTrigger; };

	double  RatioRows(double dIn = -1.0) { if (dIn >= 0) ratioRows = dIn;  return ratioRows; };
	double  RatioCols(double dIn = -1.0) { if (dIn >= 0) ratioCols = dIn;  return ratioCols; };

	double  NoiseThresh(double dIn = -1.0) { if (dIn >= 0) noiseThresh = dIn;  return noiseThresh; };
	double  PeakThresh(double dIn = -1.0) { if (dIn >= 0)  peakThresh = dIn;   return peakThresh; };

	double  XGrid(double dIn = -1.0) { if (dIn >= 0) xGrid = dIn;  return xGrid; };
	double  YGrid(double dIn = -1.0) { if (dIn >= 0) yGrid = dIn;  return yGrid; };

	double  Pixel_per_mm() {
		double dWells = (double)cols - 1.0 + ratioCols;
		if (dWells <= 0.0 || xGrid <= 0.0 || ImgWidth() <= 0) return 0.0;
		return (double)ImgWidth() / dWells / xGrid;
	};

	int     ImageBuffer(int iIn = -1) { if (iIn >= 0) imageBuffer = iIn;  return imageBuffer; };

	int     BinningFactor(int iIn = -1) { if (iIn >= 0) binningFactor = (unsigned)iIn;  return (int)binningFactor; };
	uint64_t CameraClock(int iIn = -1) { if (iIn >= 0) cameraClock = (uint64_t)iIn;  return cameraClock; };

	int64_t ImgWidth(int    iIn = -1) { if (iIn >= 0) imgWidth = iIn; return imgWidth; };
	int64_t ImgHeight(int    iIn = -1) { if (iIn >= 0) imgHeight = iIn; return imgHeight; };
	int64_t XOffset(int    iIn = -1) { if (iIn >= 0) xOffset = iIn; return xOffset; };
	int64_t YOffset(int    iIn = -1) { if (iIn >= 0) yOffset = iIn; return yOffset; };
	int     ExposureTime(int    iIn = -1) { if (iIn >= 0) exposureTime = iIn; return exposureTime; };
	unsigned FastBufferSize(int    iIn = -1) { if (iIn >= 0) fastBufferSize = (unsigned)iIn; return fastBufferSize; };
	unsigned SlowBufferSize(int    iIn = -1) { if (iIn >= 0) slowBufferSize = (unsigned)iIn; return slowBufferSize; };
	unsigned PeakBufferSize(int    iIn = -1) { if (iIn >= 0) peakBufferSize = (unsigned)iIn; return peakBufferSize; };

	bool    AutoSave(int    iIn = -1)  { if (iIn >= 0) bAutoSave = iIn > 0; return  bAutoSave; };
	bool    AutoClose(int    iIn = -1) { if (iIn >= 0) bAutoClose = iIn > 0; return  bAutoClose; };

	bool    ColorByTwitch(int    iIn = -1) { if (iIn >= 0) bColorByTwitch = iIn > 0; return  bColorByTwitch; };
	bool    ColorByBase(int    iIn = -1) { if (iIn >= 0)   bColorByBase = iIn > 0; return  bColorByBase; };

	bool    Simulate(int    iIn = -1)     { if (iIn >= 0) bSimulate = iIn > 0; return bSimulate; };

	bool    SaveVideo(int    iIn = -1) { if (iIn >= 0) bSaveVideo = iIn > 0; return  bSaveVideo; };
	bool    CompressVideo(int    iIn = -1) { if (iIn >= 0) bCompressVideo = iIn > 0; return  bCompressVideo; };
	bool    SaveTraceStats(int    iIn = -1) { if (iIn >= 0) bSaveTraceStats = iIn > 0; return  bSaveTraceStats; };

	// --- internal helpers -------------------------------------------------
	static CString myTagText(tinyxml2::XMLElement* e) {
		if (e == NULL) return CString(L"");
		const char* t = e->GetText();
		return (t != NULL) ? CString(t) : CString(L"");
	}

	// ---------------------------------------------------------------------
	// Reads the parameter file.  Returns FALSE if the file cannot be loaded
	// or has no element to read from (the old version returned TRUE always
	// and dereferenced a NULL pointer for files without <Parameters>).
	// ---------------------------------------------------------------------
	BOOL read(CString inParFile)
	{
		tinyxml2::XMLDocument doc;
		CStringA inParFileA(inParFile);
		if (doc.LoadFile(inParFileA.GetString()) != tinyxml2::XML_SUCCESS)
			return FALSE;

		tinyxml2::XMLElement* para = doc.FirstChildElement("Parameters");
		if (para == NULL) para = doc.RootElement();     // tolerate other root names
		if (para == NULL) return FALSE;

		tinyxml2::XMLElement* elem = NULL;
		int iVal = 0;
		bExportPathSet = false;

		elem = para->FirstChildElement("bSimulate");
		if (elem != NULL) elem->QueryBoolText(&bSimulate);

		elem = para->FirstChildElement("binningFactor");
		if (elem != NULL)  elem->QueryUnsignedText(&binningFactor);

		elem = para->FirstChildElement("imgWidth");
		if (elem != NULL)	elem->QueryInt64Text(&imgWidth);

		elem = para->FirstChildElement("imgHeight");
		if (elem != NULL)	elem->QueryInt64Text(&imgHeight);

		elem = para->FirstChildElement("xOffset");
		if (elem != NULL)	elem->QueryInt64Text(&xOffset);

		elem = para->FirstChildElement("yOffset");
		if (elem != NULL)	elem->QueryInt64Text(&yOffset);

		elem = para->FirstChildElement("cameraClock");
		if (elem != NULL)	elem->QueryUnsigned64Text(&cameraClock);

		elem = para->FirstChildElement("pixThresh");
		if (elem != NULL)	elem->QueryUnsignedText(&pixThresh);

		elem = para->FirstChildElement("RR");
		if (elem != NULL)	elem->QueryUnsignedText(&rr);

		elem = para->FirstChildElement("peakThresh");
		if (elem != NULL) elem->QueryDoubleText(&peakThresh);

		elem = para->FirstChildElement("noiseThresh");
		if (elem != NULL) elem->QueryDoubleText(&noiseThresh);

		elem = para->FirstChildElement("ledIntensity");
		if (elem != NULL) elem->QueryDoubleText(&ledIntensity);

		elem = para->FirstChildElement("pixUse");
		if (elem != NULL)	elem->QueryDoubleText(&pixUse);

		elem = para->FirstChildElement("duration");
		if (elem != NULL) elem->QueryDoubleText(&duration);

		elem = para->FirstChildElement("saveTime");
		if (elem != NULL) elem->QueryDoubleText(&saveTime);

		elem = para->FirstChildElement("interval");
		if (elem != NULL) elem->QueryDoubleText(&interval);

		elem = para->FirstChildElement("measurements");
		if (elem != NULL) elem->QueryIntText(&measurements);

		elem = para->FirstChildElement("ratioRows");
		if (elem != NULL) elem->QueryDoubleText(&ratioRows);

		elem = para->FirstChildElement("ratioCols");
		if (elem != NULL) elem->QueryDoubleText(&ratioCols);

		elem = para->FirstChildElement("xGrid");
		if (elem != NULL) elem->QueryDoubleText(&xGrid);

		elem = para->FirstChildElement("yGrid");
		if (elem != NULL) elem->QueryDoubleText(&yGrid);

		elem = para->FirstChildElement("exposureTime");
		if (elem != NULL)  elem->QueryIntText(&exposureTime);

		elem = para->FirstChildElement("Gain");
		if (elem == NULL) elem = para->FirstChildElement("gain");
		if (elem != NULL) elem->QueryDoubleText(&gain);

		elem = para->FirstChildElement("autoSave");
		if (elem == NULL) elem = para->FirstChildElement("autoSafe");   // old spelling
		if (elem != NULL) elem->QueryBoolText(&bAutoSave);

		elem = para->FirstChildElement("autoClose");
		if (elem != NULL) elem->QueryBoolText(&bAutoClose);

		elem = para->FirstChildElement("saveVideo");
		if (elem != NULL) elem->QueryBoolText(&bSaveVideo);

		elem = para->FirstChildElement("colorByTwitch");
		if (elem != NULL) elem->QueryBoolText(&bColorByTwitch);

		elem = para->FirstChildElement("colorByBase");
		if (elem != NULL) elem->QueryBoolText(&bColorByBase);

		elem = para->FirstChildElement("saveTraceStats");
		if (elem != NULL) elem->QueryBoolText(&bSaveTraceStats);

		elem = para->FirstChildElement("compressVideo");
		if (elem != NULL) elem->QueryBoolText(&bCompressVideo);

		elem = para->FirstChildElement("externalTrigger");
		if (elem != NULL) elem->QueryBoolText(&bExternalTrigger);

		elem = para->FirstChildElement("uvFlash");
		if (elem != NULL) elem->QueryBoolText(&bUvFlash);

		elem = para->FirstChildElement("bStimulate");
		if (elem != NULL) elem->QueryBoolText(&bStimulate);

		elem = para->FirstChildElement("reverseX");
		if (elem != NULL)	elem->QueryBoolText(&bReverseX);

		elem = para->FirstChildElement("reverseY");
		if (elem != NULL)	elem->QueryBoolText(&bReverseY);

		elem = para->FirstChildElement("frameRate");
		if (elem != NULL)	elem->QueryDoubleText(&frameRate);

		elem = para->FirstChildElement("fastBufferSize");
		if (elem != NULL)	elem->QueryUnsignedText(&fastBufferSize);

		elem = para->FirstChildElement("slowBufferSize");
		if (elem != NULL)	elem->QueryUnsignedText(&slowBufferSize);

		elem = para->FirstChildElement("imageBuffer");
		if (elem != NULL)	elem->QueryIntText(&imageBuffer);

		elem = para->FirstChildElement("peakBufferSize");
		if (elem != NULL)	elem->QueryUnsignedText(&peakBufferSize);

		elem = para->FirstChildElement("arduinoPort");
		if (elem != NULL)	elem->QueryUnsignedText(&arduinoCOM);

		elem = para->FirstChildElement("suffix");
		if (elem != NULL)  suffix = myTagText(elem);

		elem = para->FirstChildElement("exportPath");
		if (elem != NULL) {
			exportPath = myTagText(elem);
			bExportPathSet = true;
		}

		elem = para->FirstChildElement("mySet_mskEHM");
		if (elem != NULL)
		{
			char strTrim[MY_HEX_BUF_LEN];
			CStringA sTagA(myTagText(elem));       // CString is wide (Unicode build)
			int n = MyTrimCopy2(strTrim, MY_HEX_BUF_LEN, sTagA.GetString());
			if (myStr2Num2(iVal, strTrim, n))// support 0xNNNN for hex 16
				mySet_mskEHM = iVal;
		}
		return TRUE;
	}

	// ---------------------------------------------------------------------
	// Writes the parameter file.  The tags are exactly the ones read() uses
	// and the whole block is wrapped into <Parameters> so the file can be
	// read back (the old version produced a file without a root element).
	// ---------------------------------------------------------------------
	BOOL write(CString fName)
	{
		Xml Xml(fName);
		if (!Xml.ok()) return FALSE;

		Xml.openElement(L"Parameters");

		Xml.print(L"bSimulate",         L"%.0f", Simulate());
		Xml.print(L"binningFactor",     L"%.0f", (double)BinningFactor());
		Xml.print(L"pixThresh",         L"%.0f", (double)GetPixThresh());
		Xml.print(L"peakThresh",        L"%.3f", PeakThresh());
		Xml.print(L"noiseThresh",       L"%.3f", NoiseThresh());
		Xml.print(L"pixUse",            L"%.3f", PixUse(), CString("Portion of Pixels considered pole"));
		Xml.print(L"exposureTime",      L"%.0f", (double)ExposureTime());
		Xml.print(L"frameRate",         L"%.1f", FrameRate());
		Xml.print(L"imgWidth",          L"%.0f", (double)ImgWidth());
		Xml.print(L"imgHeight",         L"%.0f", (double)ImgHeight());
		Xml.print(L"xOffset",           L"%.0f", (double)XOffset());
		Xml.print(L"yOffset",           L"%.0f", (double)YOffset());
		Xml.print(L"reverseX",          L"%.0f", (double)ReverseX());
		Xml.print(L"reverseY",          L"%.0f", (double)ReverseY());
		Xml.print(L"cameraClock",       L"%.0f", (double)CameraClock());
		Xml.print(L"xGrid",             L"%.3f", XGrid(), CString("well width in mm"));
		Xml.print(L"yGrid",             L"%.3f", YGrid(), CString("well height in mm"));
		Xml.print(L"ratioRows",         L"%.3f", RatioRows(), CString("fraction of the well height used for analysis"));
		Xml.print(L"ratioCols",         L"%.3f", RatioCols(), CString("fraction of the well width used for analysis"));
		Xml.print(L"pixel_per_mm",      L"%.3f", Pixel_per_mm(), CString("derived: image width / well grid"));
		Xml.print(L"Gain",              L"%.1f", Gain());
		Xml.print(L"ledIntensity",      L"%.2f", LedIntensity());

		Xml.print(L"duration",          L"%.1f", Duration());
		Xml.print(L"saveTime",          L"%.1f", SaveTime());
		Xml.print(L"interval",          L"%.3f", Interval());
		Xml.print(L"measurements",      L"%.0f", (double)Measurements());
		Xml.print(L"autoSave",          L"%.0f", (double)AutoSave(), CString("Save at End of Measurement Time"));
		Xml.print(L"autoClose",         L"%.0f", (double)AutoClose(), CString("Close after Saving"));
		Xml.print(L"saveVideo",         L"%.0f", (double)SaveVideo());
		Xml.print(L"compressVideo",     L"%.0f", (double)CompressVideo());
		Xml.print(L"saveTraceStats",    L"%.0f", (double)SaveTraceStats(), CString("Save Avg, Dev, Min, Max, NPeak in csv format for ECT Analysis"));
		Xml.print(L"imageBuffer",       L"%.0f", (double)ImageBuffer(), CString("Number of Images kept for Video Recording"));

		Xml.print(L"slowBufferSize",    L"%.0f", (double)SlowBufferSize());
		Xml.print(L"fastBufferSize",    L"%.0f", (double)FastBufferSize());
		Xml.print(L"peakBufferSize",    L"%.0f", (double)PeakBufferSize());

		// stimulation board
		Xml.print(L"arduinoPort",       L"%.0f", (double)ArduinoCOM());
		Xml.print(L"externalTrigger",   L"%.0f", (double)ExternalTrigger());
		Xml.print(L"uvFlash",           L"%.0f", (double)UvFlash());
		Xml.print(L"bStimulate",        L"%.0f", (double)Stimulate());
		Xml.print(L"RR",                L"%.0f", (double)RR());

		Xml.print(L"colorByTwitch",     L"%.0f", (double)ColorByTwitch());
		Xml.print(L"colorByBase",       L"%.0f", (double)ColorByBase());

		CString msk;
		msk.Format(L"0x%08X", (unsigned int)get_mySet_mskEHM());
		Xml.print(L"mySet_mskEHM",      L"%ls", msk);

		Xml.print(L"suffix",            L"%ls", Suffix());
		Xml.print(L"exportPath",        L"%ls", ExportPath());
		Xml.print(L"Date",              L"%ls", myDateStamp());
		Xml.print(L"Time",              L"%ls", myTimeStamp());
		Xml.print(L"ExperimentName",    L"%ls", ExpName());
		Xml.print(L"MeasurementName",   L"%ls", MeaName());

		Xml.closeElement();
		Xml.close();

		// remember the last parameter file (used by the external parser)
		setEnvironmentC(fName);

		return TRUE;
	}

	// Stores the file name of the last parameter file in HKCU\Environment.
	BOOL setEnvironmentC(CString value)
	{
		HKEY key = NULL;
		if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Environment", 0, NULL, 0,
			KEY_SET_VALUE, NULL, &key, NULL) != ERROR_SUCCESS)
			return FALSE;

		LONG ret = RegSetKeyValueW(key, NULL, outFileVar.operator LPCWSTR(), REG_SZ,
			(const void*)value.operator LPCWSTR(),
			(DWORD)((value.GetLength() + 1) * sizeof(wchar_t)));
		RegCloseKey(key);
		return (ret == ERROR_SUCCESS);
	}
};    //end class Parameters

#endif
