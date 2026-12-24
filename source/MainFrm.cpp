
// ===========================================================================
//  MainFrm.cpp - frame window: camera, 48-well ROIs, traces, files
// ===========================================================================
//
//  Data flow for one frame (every ~20 ms at 50 fps):
//
//    myCheckFrame()            WM_TIMER, polls the camera
//      RetrieveResult()        one frame from the GigE/USB3 stream
//      addFrameBuffer()        -> m_image (for display/saving), video ring m_imageStack[]
//      analyzeFrame()
//        timestamp             from the camera clock, [s]
//        m_time.put(t)         time base of the traces
//        calcDistanceP()       -> 48 distances [px], 0.0 = failed measurement
//             MED2 (default)   eFit->myANA_48(): 2-D asymmetric Gaussian fit per
//                              pole, running on 8 threads inside my48WellFF_vF.dll
//             MED1 (fallback)  myGetImgXY_iW(): intensity weighted centroid of the
//                              brightest pixUse% of each half ROI
//        m_trace[i].put(...)   ring buffers, running statistics
//        findPeaks()           contraction = local minimum of the distance
//        AddData()             feed the 48 plot windows
//    updateScreen()            WM_TIMER at 2 Hz: drawPlots() / drawROIs()
//
//  Units: distance and everything derived from it is in *pixel*.  The .csv keeps
//  pixel, the UI converts to mm with pix2mm (= pixel per mm).  A distance of 0.0
//  means "pole not found" and is written to the file but never used for the
//  signal processing (see trace::put()).
//
//  Threading: everything in this file runs on the UI thread.  Only the pole
//  fitting inside my48WellFF_vF.dll uses worker threads; myANA_48() waits for
//  them, so one frame's analysis blocks this thread for its duration.
//
//  ROI geometry: the plate is 8 rows x 6 columns; each well is split into a left
//  and a right half with one fluorescent pole per half.  See InitROIs().
// ===========================================================================

#include "MainFrm.h"
#include "48well.h"		// //#include <afxext.h>         // MFC extensions
#include "SaveDialogWn.h"

#include "myHelper.h"
#include "DBG_print.h"
#include "Foc48Config.h"

#include "myPlot.h"
#include "trace.h"

#include "myEHM_FIT_M_01.h"

#include <chrono>       // myTimePass_ms()
#include <string>       // std::exception::what()
#include <stdlib.h>     // _wtof (set.duration over the bridge)


using namespace GenApi;
using namespace Basler_UniversalCameraParams;

// Namespace for using cout.
using namespace std;

bool bCameraEvent;
myEHM_FIT* eFit = NULL;


//Enumeration used for distinguishing different events.
enum MyEvents
{
	eMyExposureEndEvent = 100,
	eMyEventOverrunEvent = 200
};

class CSampleCameraEventHandler : public CBaslerUniversalCameraEventHandler
{
public:
	// Only very short processing tasks should be performed by this method. Otherwise, the event notification will block the
	// processing of images.
	virtual void OnCameraEvent(CBaslerUniversalInstantCamera & camera, intptr_t userProvidedId, GenApi::INode* /* pNode */)
	{
		switch (userProvidedId)
		{
		case eMyExposureEndEvent: // Exposure End event
			//cout << "Exposure End event. FrameID: " << m_camera->EventExposureEndFrameID.GetValue() << " Timestamp: " << m_camera->EventExposureEndTimestamp.GetValue() << std::endl << std::endl;
			break;
		case eMyEventOverrunEvent:  // Event Overrun event, shall be  EventOverrunEventFrameID, EventOverrunEventTimestamp
			//cout << "Event Overrun event. FrameID: " << camera.EventFrameStartOvertriggerFrameID.GetValue() << " Timestamp: " << camera.EventFrameStartOvertriggerTimestamp.GetValue() << std::endl << std::endl;
			break;
		}
	}
};

//Example of an image event handler.
class CSampleImageEventHandler : public CImageEventHandler
{
public:
	virtual void OnImageGrabbed(CInstantCamera& camera, const CGrabResultPtr& ptrGrabResult)
	{
		CBaslerUniversalInstantCamera *pCam = dynamic_cast<CBaslerUniversalInstantCamera *>(&camera);
		if (pCam != NULL)
		{
			//printf("ChunkTimestamp=%d,\tEventExposureEndTimestamp=%d\n", (unsigned long long)(pCam->ChunkTimestamp.GetValue(false, true)), (unsigned long long)(pCam->EventExposureEndTimestamp.GetValue(false, true)));
			if (bCameraEvent)
				printf("EventExposureEndFrameID=%d\n", (unsigned long long)(pCam->EventExposureEndFrameID.GetValue()));
			else
				printf("CBaslerUsbInstantCamera OnImageGrabbed called.\n");
		}

	}
};

/////////////////////////////////////////////////////////////////////////////resize
// CMainFrame

IMPLEMENT_DYNAMIC(CMainFrame, CFrameWnd)

BEGIN_MESSAGE_MAP(CMainFrame, CFrameWnd)
	ON_WM_SIZE()	
	//ON_WM_TIMER()
	ON_WM_CREATE()
	ON_WM_LBUTTONDOWN()
	ON_WM_RBUTTONDOWN()
	ON_WM_MOUSEMOVE()
	ON_WM_CLOSE()
	ON_WM_SYSCOMMAND()
	ON_MESSAGE(WM_SILA_REQUEST, OnSilaRequest)
	//ON_UPDATE_COMMAND_UI(ID_INDICATOR_SCRL, &CMainFrame::OnUpdatePane)
	//ON_WM_PAINT()
	//ON_WM_ERASEBKGND()
END_MESSAGE_MAP()

static UINT indicators[] =
{
	ID_SEPARATOR,           // status line indicator
	ID_INDICATOR_CAPS,
	ID_INDICATOR_NUM,
	ID_INDICATOR_SCRL,
};

/////////////////////////////////////////////////////////////////////////////
// CMainFrame construction/destruction
CMainFrame::CMainFrame(CWinApp *p)
{
	pParent = p;
	// TODO: add member initialization code here
	m_camera = NULL;
	h_RoiPreview = NULL;

	nWell = nRowCount*nColCount;
	m_trace=NULL;
	m_Plot=NULL;
	roiPixOffset = NULL;    //array of 48 first pixels of each ROI
	roiPixOffsetX = NULL;
	roiPixOffsetY = NULL;
	roiPixList = NULL;
	if (eFit == NULL)
		eFit = new myEHM_FIT;
}
CMainFrame::~CMainFrame()
{

	if (m_camera != NULL) {
		try {
			if (m_camera->IsGrabbing())
				m_camera->StopGrabbing();
		}
		catch (...) {}
	}

	delete[] m_trace;  m_trace = NULL;
	delete[] m_Plot;   m_Plot = NULL;
	delete[] roiPixOffset;   roiPixOffset = NULL;
	delete[] roiPixOffsetX;  roiPixOffsetX = NULL;
	delete[] roiPixOffsetY;  roiPixOffsetY = NULL;
	delete[] roiPixList;     roiPixList = NULL;
	//SetStimulationBoardStatus('b');

	if (m_camera != NULL) {
		try {
			if (m_camera->IsOpen())
				m_camera->Close();
		}
		catch (...) {}
		try {
			delete m_camera;
		}
		catch (...) {}
		m_camera = NULL;
	}
	PylonTerminate();

	if (eFit != NULL) {
		delete eFit;
		eFit = NULL;
	}	
}

ULONG CMainFrame::GetGestureStatus(CPoint /*ptTouch*/) { return 0; }

// Opens the camera (if needed), starts the stream and switches the UV
// illumination on (flash mode if the camera triggers the light via Line4).
// Never throws: a pylon error is logged and bGrabbing stays FALSE.
void CMainFrame::StartCamera()
{
	if (m_camera == NULL) return;
	try {
		if (!m_camera->IsOpen())
			m_camera->Open();
		//
		if (!m_camera->IsGrabbing())
			m_camera->StartGrabbing();
		//
		stimulationBoard.setUV(1, bUvFlash, m_camera->ExposureTime());
		//
		bGrabbing = true;
	}
	catch (const std::exception &ex) {
		// an exception must never escape into the message loop
		printf("StartCamera failed: %s\n", ex.what());
		bGrabbing = false;
	}
}

void CMainFrame::StimulationBoard_WR(const char * cIn)
{
	CStringA strShow; 
	strShow.Format("Sending %s to StimulationBoard ...", cIn);
	m_wndStatusBar.SetPaneText(m_wndStatusBar.CommandToIndex(ID_SEPARATOR), CString(strShow));
	m_wndStatusBar.UpdateWindow(); 
	//
	char * cOut = stimulationBoard.write_read(cIn);
	
	strShow.Format("Sending %s to StimulationBoard ... returns ", cIn, cOut);
	m_wndStatusBar.SetPaneText(m_wndStatusBar.CommandToIndex(ID_SEPARATOR), CString(strShow));
	m_wndStatusBar.UpdateWindow();
}

void __fastcall CMainFrame::myShowInStatusBar(const wchar_t *pStr, const int nID)
{	// nID = 0

	//m_wndStatusBar.SetPaneText(m_wndStatusBar.CommandToIndex(ID_SEPARATOR), ss);
	//m_wndStatusBar.UpdateWindow();
	//int n = m_wndStatusBar.CommandToIndex(ID_INDICATOR_SCRL);
	m_wndStatusBar.GetStatusBarCtrl().SetText(pStr, nID, SBT_NOBORDERS); //m_wndStatusBar.SetPaneText(n, pStr); //(nID == 0) ? SBT_NOBORDERS : SBT_OWNERDRAW
}

bool __fastcall CMainFrame::myDllTestLoad(void)
{
	if (eFit == NULL)return false;
	return eFit->myDllTestLoad();
}

bool __fastcall CMainFrame::mySetMEMFile(void)
{
	if (eFit == NULL)return false;
	nFrameAddIndex = 0;
	return true;
}

bool __fastcall CMainFrame::mySetMEMData(const char *pBuf)
{
	if (eFit == NULL)return false;
	return true;
}

void __fastcall CMainFrame::mySetMEMUser(void)
{
	return;
}

// enable the next incoming frame trigger the recalculating routing
void __fastcall CMainFrame::myCal_0(void)
{
	if ((mskEHM & MY_CAL_MASK) == 0)
	{
		mskEHM |= MY_CAL_MASK;
	}
}
// ---------------------------------------------------------------------------
// Well geometry handed to the DLL: 6 columns x 8 rows, each well has two poles
// separated by (xGrid - roiCols*2) pixel, the remaining height is free.
//   nSSB = { pole distance x, well height, gap x, gap y, 0, 0 }  (0 based)
// ---------------------------------------------------------------------------
void __fastcall CMainFrame::myCal_nSSB(int *nSSB)
{
	// ssB=[info.nRev2(6),info.nRev2(5)*2,info.nRev2(4)-info.nRev2(6),info.nRev2(3)-info.nRev2(5)*2,0,  0];  % 0 based
	nSSB[0] = roiCols * 2; nSSB[1] = roiRows; nSSB[2] = xGrid - nSSB[0]; nSSB[3] = yGrid - nSSB[1];	nSSB[4] = 0; nSSB[5] = 0;
}
// real recalculating routing
// ---------------------------------------------------------------------------
// Recalibrates the MED2 pole search from the current frame (menu: Re-Cal).
// myCal_1() feeds the image and the well geometry to my48WellFF_vF.dll, which
// derives the 96 pole windows and the Gaussian fit priors for the next frames.
// ---------------------------------------------------------------------------
void __fastcall CMainFrame::myCal_1(void)
{
	if (eFit != NULL)
	{
		myCal_nSSB(nSSB_0);
		const unsigned char *pucA;
		int nAdimX, nAdimY;
		pucA = (const unsigned char *)m_image.GetBuffer();
		nAdimX = imageWidth;
		nAdimY = imageHeight;
		eFit->myINIT_48(pucA, nAdimX, nAdimY, nSSB_0);
	}
}

int __fastcall CMainFrame::myToggle_Ex(int &mskVal, const unsigned int nID, const int nMSK)
{
	CMenu *pMenu = GetMenu();
	unsigned int unState = pMenu->GetMenuState(nID, MF_BYCOMMAND); //#define MF_BYCOMMAND        0x00000000L
	if (unState != 0xFFFFFFFF){
		if (unState & MF_CHECKED){
			pMenu->CheckMenuItem(nID, MF_UNCHECKED | MF_BYCOMMAND);
			mskVal &= ~nMSK;	// clear mask
		}
		else{
			pMenu->CheckMenuItem(nID, MF_CHECKED | MF_BYCOMMAND);
			mskVal |= nMSK;	// set mask
		}
	}
	return (mskVal & nMSK); // return mask bit, if return != 0 means, we need OBJ
}

// in the ROI view, display the block from the image recognition
int __fastcall CMainFrame::myViewTagToggle(void)
{
	return myToggle_Ex(mskEHM, ID_VIEW_TAG, MY_SHOW_OBJ_KASK);
}
int __fastcall CMainFrame::myNewMethodToggle(void)
{
	if (eFit == NULL)
		return 0;
	int i = myToggle_Ex(mskEHM, ID_USE_NEW_MED, MY_NEW_METHOD_MASK);
	if ((mskEHM & MY_NEW_METHOD_MASK) == 0)
		eFit->mySetThreadSleep(true);
	else
		eFit->mySetThreadSleep();
	return i;
}
int __fastcall CMainFrame::myDspPoleToggle(void)
{
	mskEHM &= ~MY_DSP_POLE_OK;
	return myToggle_Ex(mskEHM, ID_VIEW_POLE, MY_DSP_POLE_ENABLE);
}
int __fastcall CMainFrame::myMouseTrapToggle(void)
{
	return myToggle_Ex(mskEHM, ID_VIEW_NO_TRAP, MY_MOUSE_TRAP_EX);
}
// Stops the acquisition *before* closing the camera (Close() on a grabbing
// camera throws), then switches the illumination off.  Called between
// measurements and from OnClose().
void CMainFrame::StopCamera() {
	//
	printf("Stop Grabbing / close Camera\n");
	bGrabbing = false;
	if (m_camera != NULL) {
		try {
			// stop the acquisition first, Close() on a grabbing camera throws
			if (m_camera->IsGrabbing())
				m_camera->StopGrabbing();
			if (m_camera->IsOpen())
				m_camera->Close();
		}
		catch (const std::exception &ex) {
			printf("StopCamera failed: %s\n", ex.what());
		}
	}
	// illumination off after the last frame has been retrieved
	stimulationBoard.setUV(0);
}
void __fastcall  CMainFrame::myPreSetMenu(const int mskEHM_in)
{
	while (mskEHM_in != 0)
	{
		if ((mskEHM_in & MY_CAL_MASK) != 0)
		{
			myCal_0();	// set mask
		}
		if ((mskEHM_in & MY_SHOW_OBJ_KASK) != 0)
		{
			myViewTagToggle(); // will do a toggle
		}
		if ((mskEHM_in & MY_NEW_METHOD_MASK) != 0)
		{
			myNewMethodToggle(); // will do a toggle
		}
		if ((mskEHM_in & MY_DSP_POLE_ENABLE) != 0)
		{
			myDspPoleToggle(); // will do a toggle
		}	
		if ((mskEHM_in & MY_MOUSE_TRAP_EX) != 0)
		{
			myMouseTrapToggle(); // will do a toggle
		}
		break;
	}
}

// Starts one measurement: clears the ring buffers, arms the stop timer and
// begins grabbing.  Ignores the request while a measurement is still running
// (the periodic start timer can fire before a slow analysis has finished).
void CMainFrame::StartMeasurement()
{	
	// only one measurement at a time: a slow analysis must never start a second
	// measurement on top of the first one
	if (bMeasuring) {
		printf("StartMeasurement ignored, a measurement is still running\n");
		return;
	}
	KillTimer(measurementStopTimer);

	resetBuffer();   // remove this line will solve the HEAP error, Bao
	//
	iFrame = 0;
	nFrameDrops = 0;
	nFrameTimeouts = 0;
	imageStackNum = 0;          // fresh video ring for every measurement
	imageStackIndx = 0;

	measurementStartTime = myNowSec();

	StartCamera(); // has -> stimulationBoard.setUV(1, bUvFlash); 
	if (!bGrabbing) {
		printf("StartMeasurement: camera did not start\n");
		return;
	}
	//
	bMeasuring = true;
	// Add 1 Second to stop time. Save will keep the last measurementDuration seconds and noise from start will be cut
	SetTimer(measurementStopTimer, (UINT)((measurementDuration + 1.0) * 1000.0), myStopMeasurement );
}

// Ends the running measurement: saves the traces (if autoSave), then either
// closes the application (last measurement of a batch, so unattended runs
// terminate) or schedules the next one.
void CMainFrame::StopMeasurement()
{
	KillTimer(measurementStopTimer);
	//lights Off	
	bMeasuring = false;
	//
	StopCamera();
	//
	printf("Measurement %d/%d stopped, %d frame timeouts\n", iMeasurement, nMeasurement, nFrameTimeouts);
	//setTimer
	stimulationBoard.setUV(0);
	bSilaUvOn = false;

	// -----------------------------------------------------------------------
	// SiLA driven measurement: save without the modal dialog and keep the
	// application (and the SiLA server) running.  The GUI's batch semantics
	// (auto close after the last measurement) must not apply here.
	// -----------------------------------------------------------------------
	if (bSilaMode) {
		silaFrames = iFrame;
		CString sRoot, sErr;
		if (SilaSaveHeadless(sRoot, sErr)) {
			silaLastStatus = L"Finished";
			printf("SiLA measurement saved to %ls\n", sRoot.operator LPCWSTR());
		}
		else {
			silaLastStatus = L"Error";
			silaMessage = sErr;
			printf("SiLA measurement could not be saved: %ls\n", sErr.operator LPCWSTR());
		}
		silaFinishedAt = myNowSec();
		silaState = L"Idle";
		bSilaMode = false;
		return;
	}
	//
	//SetStimulationBoardStatus(L"b");
    //
	if (bAutoSave)
		Save(FALSE);
	//
	if (iMeasurement >= nMeasurement) {
		// batch mode: the application is closed after the last measurement
		OnClose();
	}
	else {
		iMeasurement = iMeasurement + 1;
		// schedule for the display; the periodic measurementStartTimer starts the run
		measurementStartTime = myNowSec() + measurementInterval;
	}
}

// ---------------------------------------------------------------------------
// Automation surface (SiLA 2)
//
// The SiLA server (FOC48SilaServer.exe) cannot own the camera: pylon, the ring
// buffers and the analysis all live here.  It therefore speaks to this window
// over the named-pipe bridge (include/SilaBridge.h) and every request below is
// executed on the UI thread, exactly like a menu click.
//
// Everything in this block keeps the "headless" promise: no dialog box is
// opened, no MessageBox blocks the UI thread, and the application is never
// closed by an automation call.
// ---------------------------------------------------------------------------

// Bridge entry point: the pipe thread posted WM_SILA_REQUEST and waits for the
// response.  Never fail without filling the response - the thread would hang.
LRESULT CMainFrame::OnSilaRequest(WPARAM wParam, LPARAM /*lParam*/)
{
	SilaRequest* pReq = reinterpret_cast<SilaRequest*>(wParam);
	if (pReq != NULL) {
		pReq->response = ExecuteSilaRequest(pReq->request);
		m_sila.CountServed();
		if (pReq->done != NULL)
			SetEvent(pReq->done);
	}
	return 0;
}

// One request line in, one response line out ("OK\t..." / "ERR\t...").
// See include/SilaBridge.h for the command list.
CString CMainFrame::ExecuteSilaRequest(const CString& request)
{
	CString cmd = request;
	CString arg;
	int tab = cmd.Find(L'\t');
	if (tab >= 0) {
		arg = cmd.Mid(tab + 1);
		cmd = cmd.Left(tab);
	}
	cmd.Trim();
	arg.Trim();
	cmd.MakeLower();

	CString res;

	if (cmd == L"ping") {
		res = L"OK\tfoc48";
	}
	else if (cmd == L"status") {
		res = L"OK\t" + SilaStatus();
	}
	else if (cmd == L"progress") {
		res.Format(L"OK\t%.1f", SilaProgress());
	}
	else if (cmd == L"frames") {
		res.Format(L"OK\t%d", bMeasuring ? iFrame : silaFrames);
	}
	else if (cmd == L"experiment") {
		res = L"OK\t" + (expName.IsEmpty() ? parameters.ExpName() : expName);
	}
	else if (cmd == L"path") {
		res = L"OK\t" + (filePath.IsEmpty() ? parameters.FilePath() : filePath);
	}
	else if (cmd == L"duration") {
		res.Format(L"OK\t%.1f", measurementDuration);
	}
	else if (cmd == L"uv") {
		res.Format(L"OK\t%d", bSilaUvOn ? 1 : 0);
	}
	else if (cmd == L"set.experiment") {
		if (arg.IsEmpty()) {
			res = L"ERR\texperiment name must not be empty";
		}
		else {
			expName = arg;
			parameters.ExpName(arg);
			filePath = parameters.FilePath();
			res = L"OK\t" + expName;
		}
	}
	else if (cmd == L"set.path") {
		if (arg.IsEmpty()) {
			res = L"ERR\tpath must not be empty";
		}
		else if (!dirExists(arg) && !CreateDirectory(arg, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) {
			res = L"ERR\tcould not create " + arg;
		}
		else {
			parameters.ExpName(expName);
			parameters.ExportPath(arg);
			filePath = parameters.FilePath();
			bFilePathSet = true;
			res = L"OK\t" + filePath;
		}
	}
	else if (cmd == L"set.duration") {
		double d = _wtof(arg);
		if (d <= 0.0 || d > 86400.0) {
			res = L"ERR\tduration must be between 0 and 86400 seconds";
		}
		else {
			measurementDuration = d;
			parameters.Duration(d);
			res.Format(L"OK\t%.1f", measurementDuration);
		}
	}
	else if (cmd == L"uv.on" || cmd == L"uv.off") {
		CString sErr;
		if (SilaSetUv(cmd == L"uv.on", sErr))
			res.Format(L"OK\t%d", bSilaUvOn ? 1 : 0);
		else
			res = L"ERR\t" + sErr;
	}
	else if (cmd == L"measure.start") {
		CString sErr;
		if (SilaStartMeasurement(sErr))
			res = L"OK\tstarted";
		else
			res = L"ERR\t" + sErr;
	}
	else if (cmd == L"measure.stop") {
		CString sErr;
		if (SilaStopMeasurement(sErr))
			res = L"OK\t" + silaRoot;
		else
			res = L"ERR\t" + sErr;
	}
	else if (cmd == L"last.result") {
		res.Format(L"OK\t%s\t%s\t%s\t%.3f\t%.3f\t%d\t%s",
			silaRoot.IsEmpty() ? L"" : silaRoot.GetString(),
			silaCsv.IsEmpty() ? L"" : silaCsv.GetString(),
			silaStats.IsEmpty() ? L"" : silaStats.GetString(),
			silaStartedAt, silaFinishedAt, silaFrames,
			silaLastStatus.GetString());
	}
	else if (cmd == L"shutdown") {
		res = L"OK\tbye";
	}
	else {
		res = L"ERR\tunknown command " + cmd;
	}

	// the wire format is one line per response
	res.Replace(L"\r", L" ");
	res.Replace(L"\n", L" ");
	return res;
}

CString CMainFrame::SilaStatus()
{
	if (bMeasuring || bSilaMode)
		return L"Measuring";
	return silaState;
}

// Progress of the running measurement [%].  The stop timer uses the same
// duration, so this matches what the user sees in the status bar.
double CMainFrame::SilaProgress() const
{
	if (!bMeasuring || measurementDuration <= 0.0)
		return 0.0;
	double elapsed = myNowSec() - silaStartedAt;
	if (elapsed <= 0.0)
		return 0.0;
	double pct = 100.0 * elapsed / measurementDuration;
	if (pct < 0.0) pct = 0.0;
	if (pct > 100.0) pct = 100.0;
	return pct;
}

// Starts one measurement for the SiLA server.  The camera is started in
// StartMeasurement(); a failure there leaves bGrabbing FALSE, which is the only
// reliable "camera not ready" signal we have.
bool CMainFrame::SilaStartMeasurement(CString& sErr)
{
	if (bMeasuring) {
		sErr = L"a measurement is already running";
		return false;
	}
	if (m_camera == NULL) {
		sErr = L"camera not initialised";
		return false;
	}
	if (filePath.IsEmpty() && parameters.FilePath().IsEmpty()) {
		sErr = L"no output path configured";
		return false;
	}

	// SiLA semantics first: set the flag so StopMeasurement() saves headless.
	bSilaMode = true;
	silaMessage.Empty();
	silaFrames = 0;
	silaStartedAt = myNowSec();
	silaFinishedAt = 0.0;
	silaLastStatus = L"Running";

	StartMeasurement();          // resets the buffers, starts the camera and the stop timer
	if (!bMeasuring) {
		bSilaMode = false;
		silaState = L"Error";
		sErr = L"camera did not start (check the pylon connection)";
		return false;
	}

	silaState = L"Measuring";
	return true;
}

// Stops a SiLA measurement early and saves what has been acquired.
bool CMainFrame::SilaStopMeasurement(CString& sErr)
{
	if (!bMeasuring) {
		sErr = L"no measurement is running";
		return false;
	}
	silaState = L"Stopping";
	StopMeasurement();           // sees bSilaMode and saves headless
	if (silaLastStatus == L"Error") {
		sErr = silaMessage;
		return false;
	}
	return true;
}

// UV illumination (380 nm) through the stimulation board.
bool CMainFrame::SilaSetUv(bool bOn, CString& sErr)
{
	long long int exposure = -1;
	if (m_camera != NULL) {
		try {
			exposure = (long long int)m_camera->ExposureTime();
		}
		catch (...) {
			exposure = -1;
		}
	}
	if (!bStimulationBoardOK) {
		sErr = L"the stimulation board is not connected";
		return false;
	}
	if (stimulationBoard.setUV(bOn ? 1 : 0, bUvFlash, exposure) == 0 && bOn) {
		sErr = L"the stimulation board did not accept the UV command";
		return false;
	}
	bSilaUvOn = bOn;
	return true;
}

// Headless save: the same file set as Save(), but without the dialog.
//
//   <exportPath>\<experiment>\<YYYYMMDD><a..z>.csv        traces
//   ...xml / ...stats.xml / ...trace.csv / ...bmp / ...avi
//
// The measurement name is the first free <date><letter> in the experiment
// folder - the same names SaveDialogWn::updateMeaList() offers to the user.
bool CMainFrame::SilaSaveHeadless(CString& sRoot, CString& sErr)
{
	if (expName.IsEmpty())
		expName = parameters.ExpName();
	if (filePath.IsEmpty())
		filePath = parameters.FilePath();
	if (filePath.IsEmpty()) {
		sErr = L"no output path configured";
		return false;
	}

	if (!dirExists(filePath) && !CreateDirectory(filePath, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) {
		sErr = L"could not create " + filePath;
		return false;
	}

	CString base = filePath + L"\\" + myDateStamp();
	CString root;
	for (wchar_t c = L'a'; c <= L'z'; c++) {
		CString name;
		name.Format(L"%s%c", base.GetString(), c);
		if (!fileExists((name + L".csv").GetString())) {
			root = name;
			meaName = name.Mid(base.GetLength());
			break;
		}
	}
	if (root.IsEmpty()) {
		sErr = L"no free measurement name for " + base;
		return false;
	}

	CString outFileTrace = root + L".csv";
	CString outFileParam = root + L".xml";
	CString outFileStats = root + L".stats.xml";
	CString outFileTraceStats = root + L".trace.csv";
	CString outFileImg = root + L".bmp";
	CString outFileVideo = root + L".avi";

	printf("SiLA save: writing traces to %ls\n", outFileTrace.operator LPCWSTR());

	writeTraces(outFileTrace);
	parameters.write(outFileParam);
	writeStats(outFileStats);
	if (parameters.SaveTraceStats())
		saveTraceStats(outFileTraceStats);

	if (m_ptrGrabResult.IsValid() && m_ptrGrabResult->GrabSucceeded()) {
		CPylonImage imgOut;
		imgOut.AttachGrabResultBuffer(m_ptrGrabResult);
		imgOut.Save(ImageFileFormat_Bmp, ((CStringA)outFileImg).GetString());
		imgOut.Release();
	}
	if (parameters.SaveVideo()) {
		saveAvi(outFileVideo);
		bKeepUncompressedVideo = false;
		if (parameters.CompressVideo())
			compressFile(outFileVideo, bKeepUncompressedVideo);
	}

	rootName = root;
	silaRoot = root;
	silaCsv = outFileTrace;
	silaStats = outFileStats;

	// Persist the session pointer for the next start (same as Save()).
	{
		Foc48Config cfg;
		cfg.parameterFile = parameterFile;
		cfg.exportPath = parameters.ExportPath();
		cfg.experimentName = expName;
		cfg.measurementName = meaName;
		cfg.lastCsv = outFileTrace;
		cfg.lastSaved = myDateStamp() + L" " + myTimeStamp();
		try {
			if (m_camera != NULL)
				cfg.cameraSerial = CString(m_camera->GetDeviceInfo().GetSerialNumber().c_str());
		}
		catch (...) {
		}
		CString cfgPath = Foc48Config::defaultPath();
		if (!cfg.save(cfgPath))
			printf("Could not write config %ls\n", cfgPath.operator LPCWSTR());
	}

	sRoot = root;
	return true;
}

// Starts FOC48SilaServer.exe from the program directory (if present).  The
// server is a separate process: it serves SiLA 2 (gRPC/TLS) and reaches the
// instrument only through the pipe above.  A second instance exits by itself
// (single-instance mutex), so calling this from two GUIs is harmless.
void CMainFrame::SilaLaunchServer()
{
	wchar_t exePath[MAX_PATH] = { 0 };
	if (::GetModuleFileNameW(NULL, exePath, MAX_PATH) == 0)
		return;

	CString dir(exePath);
	int slash = dir.ReverseFind(L'\\');
	if (slash < 0)
		return;
	dir = dir.Left(slash);

	CString server = dir + L"\\sila\\FOC48SilaServer.exe";
	if (!fileExists(server.GetString())) {
		// fall back to the program directory itself (development build)
		server = dir + L"\\FOC48SilaServer.exe";
	}
	if (!fileExists(server.GetString())) {
		printf("SiLA server not found (%ls) - automation only through the pipe\n", server.operator LPCWSTR());
		return;
	}

	CString args;
	args.Format(L"--pipe \"%s\"", m_sila.PipeName().GetString());

	SHELLEXECUTEINFOW sei = { 0 };
	sei.cbSize = sizeof(sei);
	sei.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOCLOSEPROCESS;
	sei.lpFile = server;
	sei.lpParameters = args;
	sei.lpDirectory = dir;
	sei.nShow = SW_HIDE;

	if (ShellExecuteExW(&sei)) {
		if (sei.hProcess != NULL)
			CloseHandle(sei.hProcess);
		printf("SiLA server started: %ls\n", server.operator LPCWSTR());
	}
	else {
		printf("SiLA server could not be started (%lu)\n", GetLastError());
	}
}

void CMainFrame::mySetTimer()
{
	// make sure no timer is running twice after a restart
	KillTimer(checkFrameTimer);
	KillTimer(updateScreenTimer);
	KillTimer(measurementStartTimer);

	SetTimer(checkFrameTimer,		checkFrameInterval,				myCheckFrame);
	SetTimer(updateScreenTimer,		(int)updateScreenInterval,		myUpdateScreen);
	SetTimer(measurementStartTimer, (int)(measurementInterval * 1000),	myStartMeasurement);
}

int CMainFrame::OnCreate(LPCREATESTRUCT lpCreateStruct)
{
	if (CFrameWnd::OnCreate(lpCreateStruct) == -1)
		return -1;
	if (!m_wndStatusBar.Create(this))
	{
		TRACE0("Failed to create status bar\n");
		return -1;      // fail to create
	}
	m_wndStatusBar.SetIndicators(indicators, sizeof(indicators) / sizeof(UINT));

	unsigned int nID, nStyle;
	int nWidth;
	for (int i = 1; i < 3; i++){
		m_wndStatusBar.GetPaneInfo(i, nID, nStyle, nWidth);
		nWidth = 57;//nWidth *= 2;
		m_wndStatusBar.SetPaneInfo(i, nID, nStyle, nWidth);
	}
	//int timerID = SetTimer(MY_TIMER_UPDATE_ID, MY_TIMER_UPDATE_LAG, myTimerUpdate);

	// -----------------------------------------------------------------------
	// Automation: publish the named-pipe bridge and start the SiLA 2 server.
	// Both are optional - without them the program is the interactive GUI it
	// has always been.
	// -----------------------------------------------------------------------
	if (!m_sila.Start(this))
		printf("SilaBridge: automation interface not available\n");
	SilaLaunchServer();

	return 0;
}

BOOL CMainFrame::PreCreateWindow(CREATESTRUCT& cs)
{
	if (!CFrameWnd::PreCreateWindow(cs))
		return FALSE;
	// TODO: Modify the Window class or styles here by modifying
	//  the CREATESTRUCT cs

	//cs.dwExStyle &= ~WS_EX_CLIENTEDGE;
	//cs.lpszClass = AfxRegisterWndClass(0);
	return TRUE;
}


afx_msg void CMainFrame::OnLButtonDown(UINT nFlags, CPoint point)
{
	bDrawROIs = bDrawROIs ? FALSE : TRUE;
	int myShow = bDrawROIs ? SW_HIDE : SW_SHOW;

	if (myShow)
		drawROIs(true);	// this will clear the right part of the image
	
	for (int i = 0; i < nWell; i++)	m_Plot[i].ShowWindow(myShow);

	if (!myShow){
		drawROIs();       // here we draw ROI, this will not get any delay!
		if (nDrawROIs==0)
			nDrawROIs++; // skip the next timer event based update
	}

	if ((mskEHM & MY_MOUSE_TRAP_EX) == 0)
	{
		if ((int)nFlags == -2)   // 0xfffffffe
			SetCapture();
		else
			::ReleaseCapture();
	}
	//CFrameWnd::OnLButtonDown(nFlags, point);
}

#define MY_LButtonDown		0x01
#define MY_RButtonDown		0x02
#define MY_MButtonDown		0x010
wchar_t * __fastcall myMOUSEKEY(int nFlags, wchar_t *wSTin = NULL)
{
	wchar_t wST[10] = { L'L', L' ', L' ', L'M', L' ', L' ', L'R', L' ', L' ', 0 };
	//                    0     1     2     3     4     5     6     7     9
	if ((nFlags&MY_LButtonDown) != 0)
		wST[1] = L'*';
	if ((nFlags&MY_MButtonDown) != 0)
		wST[4] = L'*';
	if ((nFlags&MY_RButtonDown) != 0)
		wST[7] = L'*';
	wchar_t *ww;
	if (wSTin != NULL){
		memcpy(wSTin, wST, sizeof(wST));
		ww = wSTin;
	}
	else wSTin = wST;
	return ww;
}
#define	MY_DSP_L1		170
#define	MY_DSP_W		20
#define	MY_DSP_L2		(MY_DSP_L1 - MY_DSP_W)

afx_msg void CMainFrame::OnMouseMove(UINT nFlags, CPoint point) 
{
	if (bDrawROIs) {
		// during move, display the image co-ordinate
		wchar_t wST[MY_DSP_L1];
		swprintf_s(wST, MY_DSP_L1 - 1, L"OnMouseMove: nFlags=0x%08x, x=%d,y=%d %ls", nFlags, point.x, point.y, myMOUSEKEY(nFlags, wST + MY_DSP_L2));
		m_wndStatusBar.GetStatusBarCtrl().SetText(wST, 0, SBT_NOBORDERS);

		CFrameWnd::OnMouseMove(nFlags, point);
		// 5,5
		RECT irr;
		GetWindowRect(&irr);
		// remap to image
		//printf("%d,%d\n",point.x, point.y);
	}
}

// ---------------------------------------------------------------------------
// Computes the ROI grid from the image size and the plate parameters.
//
//   xGrid, yGrid  distance between two well centres [px]
//   roiRows       ROI height  = ratioRows * yGrid
//   roiCols       ROI width   = ratioCols * xGrid / 2   (one pole per half well)
//   nRoiPix       number of pixels of one ROI half
//
// roiPixList[]  = pixel offsets of the ROI relative to the ROI origin
//                 (row-major: i * imageWidth + j, i < roiRows, j < roiCols)
// roiPixOffset[] = absolute offset of the top-left pixel of each well's left
//                 half; the right half starts roiCols pixels to the right
// nWellXY[i]    = {x, y} of the ROI origin of well i in image coordinates
// ---------------------------------------------------------------------------
bool CMainFrame::InitROIs()
{
	//the camera records only the net ROIs
	//so the first Pixel points to the lop left corner of ROI[1] 
	//and the last Pixel to  the bottom wight corner of ROI[48]
	
	//imageHeight = m_camera->Height();
	//imageWidth  = m_camera->Width();

	// imageWidth / imageHeight are the sensor size in pixel
	ratioRows = parameters.RatioRows();
	ratioCols = parameters.RatioCols();

	yGrid = (int)(((double)imageHeight) / ((double)nRowCount - 1 + ratioRows));
	xGrid = (int)(((double)imageWidth) / ((double)nColCount - 1 + ratioCols));

	pix2mm = xGrid / xGrid_mm;
	// one single mm scale for the whole program (the parameter class had a
	// second, inconsistent definition)
	pixel_per_mm = pix2mm;

	printf(" imageWidth X imageHeight = %d X %d\n", imageWidth, imageHeight); 
	printf("      xGrid X yGrid       = %d X %d\n", xGrid, yGrid);

	roiRows = (int)(yGrid * ratioRows);
	// roiCols is divided by 2 bacause we separate left and right Poles
	roiCols = (int)(xGrid * ratioCols / 2);
	//
	nRoiPix = roiRows * roiCols;
	//
	// (re)allocate - InitROIs() can be called again after a recalibration
	delete[] roiPixList;     roiPixList = NULL;
	delete[] roiPixOffset;   roiPixOffset = NULL;
	delete[] roiPixOffsetX;  roiPixOffsetX = NULL;
	delete[] roiPixOffsetY;  roiPixOffsetY = NULL;
	//
	roiPixList = new int[nRoiPix];                //array of roiPix
	//
	printf("roiRows   X roiCols   = %d X %d\n", roiRows, roiCols);
	printf("nRowCount X nColCount = %d X %d\n", nRowCount, nColCount);
	//printf("dRowCount X dColCount = %.2f X %.2f\n", dRowCount, dColCount);
	//
	// make a list of offsets per ROI
	//The referenc is the top left pixel
	//
	int k;
	//int xPosR, xPosL;
	//
	//
	k = 0;
	for (int i = 0; i < roiRows; i++) {
		//xPosL = roiCols;
		//xPosR = 0;
		for (int j = 0; j < roiCols; j++) {
			roiPixList[k] = i * (int)imageWidth + j;
			k++;
		}
	}
	//
	// make a list of first pointer for 48 roi pairs
	//
	nWell = nRowCount*nColCount;
	roiPixOffset = new int[nWell];
	roiPixOffsetX = new int[nColCount];
	roiPixOffsetY = new int[nRowCount];
	//

	printf("roiCols X roiRows = %d X %d\n", roiCols, roiRows);
	// The list should contain the first top left pixel of each ROI
	//int	firstRoiPix = (int) yGrid * (1.0 - ratioRows)/2 +  xGrid * (1.0 - ratioCols) / 2;
	//
	//firstRoiPix -= 222;
	//
	for (int i = 0; i < nRowCount; i++) {
		roiPixOffsetY[i] =  yGrid * (int)imageWidth * i;
	}

	for (int j = 0; j < nColCount; j++) {
		roiPixOffsetX[j] = (int)xGrid * j;
	}

	k = 0;
	// before change, RAW and COL are not correct, now it is correct //AAA
	//for (int j = 0; j < nColCount; j++) {
	//for (int i = 0; i < nRowCount; i++) {
	sWell.RemoveAll();
	char *P ="ABCDEFGH" ;
	char *N = "123456";
	char buf[3] = { 0 };
	for (int i = 0; i < nRowCount; i++) {
		for (int j = 0; j < nColCount; j++) {
			roiPixOffset[k] = roiPixOffsetX[j] + roiPixOffsetY[i]; nWellXY[k][0] = roiPixOffsetX[j]; nWellXY[k][1] = yGrid * i;
			buf[0] = P[i % 8];
			buf[1] = N[j % 6]; 
			sWell.Add(CString(buf));
			k++;
		}
	}
	//
	if (mySetMEMFile()) {
		mySetMEMUser();
	}
	return true;
}

// Stops all periodic work, the camera and the illumination.  Safe to call more
// than once (also used on error paths of InitInstance).
void CMainFrame::OnClose()
{
	// stop all periodic work before the camera is closed - the old version left
	// the timers running while the objects were torn down
	KillTimer(checkFrameTimer);
	KillTimer(updateScreenTimer);
	KillTimer(measurementStartTimer);
	KillTimer(measurementStopTimer);

	// automation first: no request may reach the UI thread while it tears down
	m_sila.Stop();
	bSilaMode = false;
	silaState = L"Idle";

	bMeasuring = false;
	StopCamera();
	stimulationBoard.setUV(0);
	//SetStimulationBoardStatus(L"b");
	CFrameWnd::OnClose();
}

bool CMainFrame::SetSavePath()
{
	SaveDialogWn saveDlg(NULL);	
	
	saveDlg.ExportPath(parameters.ExportPath());
	saveDlg.SaveCaption = L"Save Path";
	//	
	if ( saveDlg.DoModal() == IDOK) {
		expName = saveDlg.ExpName();
		filePath = saveDlg.FilePath();
		bFilePathSet = true;
	}
	//
	return true;
}

void myError(HWND hWnd, const char *lpFunction, int dw)
{
	// Retrieve the system error message for the last-error code

	void *lpMsgBuf;
	void *lpDisplayBuf;

	FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER|FORMAT_MESSAGE_FROM_SYSTEM|FORMAT_MESSAGE_IGNORE_INSERTS,NULL,dw,MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),(LPSTR)&lpMsgBuf,0, NULL);

	int n = (int)(strlen((char*)lpMsgBuf) + strlen(lpFunction) + 60);
	lpDisplayBuf = LocalAlloc(LMEM_ZEROINIT, n);

	int n2 = sprintf_s((char *)lpDisplayBuf, n, "%s failed with error %d: %s", lpFunction, dw, (char *)lpMsgBuf);

	printf((char*)lpDisplayBuf);
	//MessageBoxA(hWnd, (char*)lpDisplayBuf, "Error", MB_OK);

	LocalFree(lpMsgBuf);
	LocalFree(lpDisplayBuf);
	
}

// ---------------------------------------------------------------------------
// Interactive export (right click / double click = interactive, FALSE = autoSave
// at the end of a measurement).  Writes, for the given root name:
//   .csv        raw traces (numbers only, 0.00 = failed measurement)
//   .xml        the parameters of this run
//   .stats.xml  per-well statistics
//   .trace.csv  optional summary (parameters.SaveTraceStats)
//   .bmp        last frame
//   .avi         video ring (parameters.SaveVideo), optionally 7z compressed
// ---------------------------------------------------------------------------
bool CMainFrame::Save(bool bInteractive)
{
	bool bRes = false;
	while (1){
		//
		INT_PTR nRet = -1;
		//
		SaveDialogWn saveDlg(NULL);
		//	
		//saveDlg.SaveCaption.Format(L"Save %.0f sec", measurementDuration);

		bAutoClose = parameters.AutoClose();

		saveDlg.SaveTime(saveTime);
		saveDlg.AutoClose(bAutoClose);


		//saveDlg.SaveCaption.Format(L"Save %.0f sec", saveTime);

		saveDlg.ExportPath(parameters.ExportPath());
		saveDlg.ExpName(expName);
		saveDlg.Suffix(suffix);
		//
		if (!bInteractive && !bFilePathSet) {
			MessageBox(L"Automatic Saving requires FilePath be set", filePath, MB_OKCANCEL | MB_ICONWARNING);
			break;
		}
		//	
		saveDlg.bInteractive = bInteractive;

		int ret = (int)saveDlg.DoModal();

		if (ret == IDOK) {
			expName = saveDlg.ExpName();
			meaName = saveDlg.MeaName();
			filePath = saveDlg.FilePath();
			rootName = saveDlg.FileRoot();
			//bSaveAll     = saveDlg.bSaveAll;
			saveTime = saveDlg.SaveTime();
			bAutoClose = saveDlg.AutoClose();

			bFilePathSet = true;

			//expName = saveDlg.GetExpName();
			//
			CString outFileTrace = rootName + L".csv";
			CString outFileParam = rootName + L".xml";
			CString outFileStats = rootName + L".stats.xml";
			CString outFileTraceStats = rootName + L".trace.csv";
			CString outFileImg = rootName + L".bmp";
			CString outFileVideo = rootName + L".avi";
			//
			printf("Write Traces to %ls\n", outFileTrace);
			//
			//
			if (!dirExists(filePath)) {
				if (IDCANCEL == MessageBox(L"Create New Directory?", filePath, MB_OKCANCEL | MB_ICONWARNING))
					break;

				if (!CreateDirectory(filePath, NULL)) {
					MessageBox(L"Failed to create", filePath, MB_OK | MB_ICONWARNING);
					break;
				}
			}

			if (fileExists(outFileTrace)) {
				if (IDCANCEL == MessageBox(L"Overwrite Existing Outfile?", outFileTrace, MB_OKCANCEL | MB_ICONWARNING))
					break;

				if (DeleteFileW(outFileTrace) == 0 && GetLastError() != ERROR_FILE_NOT_FOUND) {
					MessageBox(L"Failed to Delete", outFileTrace, MB_OK | MB_ICONWARNING);
					break;
				}

				if (DeleteFileW(outFileParam) == 0 && GetLastError() != ERROR_FILE_NOT_FOUND) {
					MessageBox(L"Failed to Delete", outFileParam, MB_OK | MB_ICONWARNING);
					break;
				}

				if (DeleteFileW(outFileStats) == 0 && GetLastError() != ERROR_FILE_NOT_FOUND) {
					MessageBox(L"Failed to Delete", outFileStats, MB_OK | MB_ICONWARNING);
					break;
				}
			}
			//
			writeTraces(outFileTrace);
			//
			parameters.write(outFileParam);
			//parameters.setEnvironmentC(outFileParam);

			printf("Write Stats to %ls\n", outFileStats);
			writeStats(outFileStats);
			//
			if (parameters.SaveTraceStats())
				saveTraceStats(outFileTraceStats);

			printf("Write Image to %ls\n", outFileImg);
			// Save from a local image object.  The old code called
			// m_image.Release() here, which left the live display and the next
			// analysis without a buffer (crash when saving during a measurement).
			if (m_ptrGrabResult.IsValid() && m_ptrGrabResult->GrabSucceeded()) {
				CPylonImage imgOut;
				imgOut.AttachGrabResultBuffer(m_ptrGrabResult);
				imgOut.Save(ImageFileFormat_Bmp, ((CStringA)outFileImg).GetString());
				imgOut.Release();
			}
			if (parameters.SaveVideo())
			{
				printf("Write Video to %ls\n", outFileVideo);
				saveAvi(outFileVideo);
				bKeepUncompressedVideo = false;
				if (parameters.CompressVideo()) {
					printf("Compress Video File\n");
					compressFile(outFileVideo, bKeepUncompressedVideo);
				}
			}
			// Persist the session pointer for the next start.
			{
				Foc48Config cfg;
				cfg.parameterFile = parameterFile;
				cfg.exportPath = parameters.ExportPath();
				cfg.experimentName = expName;
				cfg.measurementName = meaName;
				cfg.lastCsv = outFileTrace;
				cfg.lastSaved = myDateStamp() + L" " + myTimeStamp();
				try {
					if (m_camera != NULL)
						cfg.cameraSerial = CString(m_camera->GetDeviceInfo().GetSerialNumber().c_str());
				}
				catch (...) {
				}
				CString cfgPath = Foc48Config::defaultPath();
				if (!cfg.save(cfgPath))
					printf("Could not write config %ls\n", cfgPath.operator LPCWSTR());
			}
		}

		if (bAutoClose)
			OnClose();
		bRes = true;  break;
	}
	return bRes;
}

// ---------------------------------------------------------------------------
// Compresses the AVI with 7-Zip (C:\Labhub\Import\7za.exe) and optionally
// deletes the uncompressed file.
// ---------------------------------------------------------------------------
bool CMainFrame::compressFile(CString fNameIn, bool bKeepSource) {

	char mySHPARA[400];
	CString fNameOut = fNameIn + L".7z";

	int n2 = sprintf_s(mySHPARA, 299, "a -aoa %ls %ls", fNameOut.operator LPCWSTR(), fNameIn.operator LPCWSTR());
		
	SHELLEXECUTEINFOA ShExecInfo = { 0 };
	ShExecInfo.cbSize = sizeof(SHELLEXECUTEINFOA);
	ShExecInfo.fMask = SEE_MASK_NOCLOSEPROCESS;
	ShExecInfo.hwnd = NULL;
	ShExecInfo.lpVerb = NULL;
	ShExecInfo.lpFile = "C:\\Labhub\\Import\\7za.exe";
	ShExecInfo.lpParameters = mySHPARA;
	ShExecInfo.lpDirectory = NULL;
	ShExecInfo.nShow = SW_HIDE;
	ShExecInfo.hInstApp = NULL;
	
	//MessageBox(L"Start Compression, might take minutes", L"SLOW - WARNING", MB_ICONWARNING);
	printf("Compress File %ls\n", fNameIn);

	if (ShellExecuteExA(&ShExecInfo) == TRUE) {
		WaitForSingleObject((HANDLE)ShExecInfo.hProcess, INFINITE);
	}
	else {
		myError(NULL, "ShellExecuteExA Error: ", GetLastError());
	}
	CloseHandle((HANDLE)ShExecInfo.hProcess);

	if (!bKeepSource && fileExists(fNameIn) && fileExists(fNameOut))
						DeleteFileW(fNameIn);
		

	return true;
}

// ---------------------------------------------------------------------------
// Exports the video ring as single BMPs (<root>.<nnnn>.bmp) - useful to inspect
// a measurement frame by frame.
// ---------------------------------------------------------------------------
bool CMainFrame::saveTiffs(CString rootname) {
	CString str;
	int n = 1;
	if (imageStackNum > imageStackSize) {
		for (int i = imageStackIndx + 1; i < imageStackSize; i++) {
			str.Format(L"%s.%04d.bmp", rootName, n++);
			m_image.AttachGrabResultBuffer(m_imageStack[i]);
			m_image.Save(ImageFileFormat_Bmp, ((CStringA)str).GetString());
			m_image.Release();
			m_imageStack[i].Release();
		}
	}

	for (int i = 0; i <= imageStackIndx; i++) {
		str.Format(L"%s.%04d.bmp", rootName, n++);
		m_image.AttachGrabResultBuffer(m_imageStack[i]);
		m_image.Save(ImageFileFormat_Bmp, ((CStringA)str).GetString());
		m_image.Release();
		m_imageStack[i].Release();
	}
	return true;
}

// ---------------------------------------------------------------------------
// Exports the video ring (m_imageStack) as AVI.  The pixel format and the image
// size are read from the camera, the playback rate is the current frame rate.
// Note: if the analysis limits the real rate, playback is faster than reality -
// the trace time stamps are the authoritative time base.
// ---------------------------------------------------------------------------
bool CMainFrame::saveAvi(CString outfile)
{
	// Create an AVI writer object.
	ULARGE_INTEGER FreeBytesCaller;
	ULARGE_INTEGER TotalBytes;
	ULARGE_INTEGER FreeBytes;

	GetDiskFreeSpaceExA( CStringA(filePath), &FreeBytesCaller, &TotalBytes, &FreeBytes);

	CAviWriter aviWriter;
	// The AVI writer supports the output formats PixelType_Mono8,
	// PixelType_BGR8packed, and PixelType_BGRA8packed.
	EPixelType aviPixelType = PixelType_BGR8packed;

	// The frame rate used for playing the video (play back frame rate).
	const int cFramesPerSecond = (int)m_camera->AcquisitionFrameRate();
		
	
	// Get the required camera settings.
	CIntegerPtr width(m_camera->GetNodeMap().GetNode("Width"));
	CIntegerPtr height(m_camera->GetNodeMap().GetNode("Height"));
	CEnumerationPtr pixelFormat(m_camera->GetNodeMap().GetNode("PixelFormat"));
	if (pixelFormat.IsValid())
	{
		// If the camera produces Mono8 images use Mono8 for the AVI file.
		if (pixelFormat->ToString() == "Mono8")
		{
			aviPixelType = PixelType_Mono8;
		}
	}
	// Optionally set up compression options.
	SAviCompressionOptions* pCompressionOptions = NULL;
	// Uncomment the two code lines below to enable AVI compression.
	// A dialog will be shown for selecting the codec.
	//SAviCompressionOptions compressionOptions( "MSVC", true);
	//pCompressionOptions = &compressionOptions;

	// Open the AVI writer.
	aviWriter.Open(
		CStringA(outfile).operator LPCSTR(),
		cFramesPerSecond,
		aviPixelType,
		(uint32_t)width->GetValue(),
		(uint32_t)height->GetValue(),
		ImageOrientation_BottomUp, // Some compression codecs will not work with top down oriented images.
		pCompressionOptions);

	int n = 1;
	if (imageStackNum > imageStackSize) 
		for (int i = imageStackIndx + 1; i < imageStackSize; i++) 
			aviWriter.Add(m_imageStack[i]);			
	
	for (int i = 0; i <= imageStackIndx; i++) 
		aviWriter.Add(m_imageStack[i]);		

	return true;
}

// ---------------------------------------------------------------------------
// Refreshes the 48 plots: live statistics, auto-scaled Y range, background
// colour by peak height (or baseline) and an Invalidate() per window.
// Called every 500 ms from updateScreen() while a measurement runs.
// ---------------------------------------------------------------------------
void CMainFrame::drawPlots(){
	double delta = 0.0;
	double upper, lower;
	for (int i = 0; i < nWell; i++) {
		// live statistics: they used to be refreshed only when a peak was found,
		// so RR / FOC / baseline / SNR were frozen between contractions
		m_Plot[i].m_stats[1].dValue = m_trace[i].getRR();
		m_Plot[i].m_stats[2].dValue = m_trace[i].getPeak() * 100.0;
		m_Plot[i].m_stats[3].dValue = (pix2mm > 0.0) ? m_trace[i].getBaseline() / pix2mm : 0.0;
		m_Plot[i].m_stats[4].dValue = m_trace[i].getSNR();

		delta = m_trace[i].slowTrace.range() * 0.3;
		if (delta <= 0.0) delta = 1.0;                  // empty or flat trace
		upper = m_trace[i].slowTrace.MAX() + delta;
		lower = min(m_trace[i].slowTrace.MIN(), m_trace[i].cutOff) - delta;
		if (upper <= lower) upper = lower + 1.0;        // never pass a degenerate range to the plot
		m_Plot[i].SetLYRange(lower, upper);

		if (bColorByTwitch)       //                    Value         Green   Yellow  Red
			m_Plot[i].m_plotBkColor = numToRGB(m_trace[i].getPeak(), 0.010,   0.008, 0.003);
		else if (bColorByBase && pixel_per_mm > 0.0)
			m_Plot[i].m_plotBkColor = numToRYGYR(m_trace[i].slowTraceAVG()/pixel_per_mm , 3.0, 3.3, 3.9, 4.1, 4.2);

		// Invalidate() only - WM_PAINT is coalesced by the message loop.  The old
		// UpdateWindow() painted 48 windows synchronously twice per second and
		// blocked the frame acquisition.
		m_Plot[i].Invalidate();
	}
}

// small helper: clamps a colour component to a valid 0..255 range
static long myClamp255(double d)
{
	if (d < 0.0) return 0;
	if (d > 255.0) return 255;
	return (long)(d + 0.5);
}

COLORREF CMainFrame::numToRYGYR(double V, double Rl, double Yl, double G, double Yh, double Rh) {
	
	long dMax = 255;
	long dMin = 80;

	long dRange = dMax - dMin;

	long mR = (long)dMax;
	long mG = (long)dMax;
	long mB = (long)dMax;
	//
	if (V < Rl) {
		// Pure Red;  (255,  0,  0)
		mR = (long)dMax;
		mG = (long)dMin;
		mB = (long)dMin;
	}
	else if ( V < Yl)
	{
		// Red->Yelow, increase Green
		// (255,  0,  0)  -> (255, 255, 0)
		mR = (long)dMax;
		mG = (long)(dMin + dRange * (V - Rl) / (Yl - Rl));
		mB = (long)dMin;
	}
	else if ( V < G) {
		//yellow -> green
		// (255, 255, 0)  -> (  0, 255,   0)
		mR = (long)(dMax - dRange * (V - Yl) / (G - Yl));
		mG = (long)dMax;
		mB = (long)dMin;
	}
	else if (V < Yh) {
		// green -> yellow
		// (  0, 255, 0)  -> ( 255, 255,   0)
		// BUGFIX: the old code used (V - Yh) instead of (V - G), which produced
		// negative red values (and therefore invalid COLORREFs)
		mR = (long)((Yh > G) ? (dMin + dRange * (V - G) / (Yh - G)) : dMax);
		mG = (long)dMax;
		mB = (long)dMin;
	}
	else if (V < Rh) {
		// yellow -> red
		// (  255, 255, 0)  -> ( 255,   0,   0)
		mR = (long)dMax;
		mG = (long)((Rh > Yh) ? (dMin + dRange * (Rh - V) / (Rh - Yh)) : dMin);
		mB = (long)dMin;
	}
	else {
		// Pure Red;  (255,  0,  0)
		mR = dMax;
		mG = dMin;
		mB = dMin;
	}
	return RGB(myClamp255(mR), myClamp255(mG), myClamp255(mB));
}

COLORREF CMainFrame::numToRYG(double V, double R, double Y, double G) {
	double dV = V - G;
	double dY = Y - G;
	double dR = R - G;

	long dMax = 255;
	long dMin = 80;

	long mR = dMax;
	long mG = dMax;
	long mB = dMax;
	//
	if (V < R) {
	// Pure Red;
	mB = dMin;
	mG = dMin;
	} 
	else if (dV / dY < 1)
	{
		// white -> Yellow 0-255 white -> yellow
		//set BK color AAA
		//unsigned int j = m_Plot[i].m_stats[2].dValue * 10;
		mB = (long)(dMax - dMin * (dV / dY));
		//log(val) / log(1000) * 512;   
		// 0-255 white -> yellow,   256-512  yellow -> red
	}
	else if (dV / dR < 1) {
		//yellow -> red 256-512  
		//col = (col < 256) ? (((255 - col) << 16) + 0x0000ffff) : (((512 - col) << 8) + 0x000000ff);
		mG = (long)(dMax - dMin * dV / dY);
		mB = dMin;
	}
	else  {
		// alles gut
	}
	return mR + (mG << 8) + (mB << 16);
}

COLORREF CMainFrame::numToRGB(double V, double G, double Y, double R){
	double dV = V - G;
	double dY = Y-G;
	double dR = R - G;

	long dMax = 255;
	long dMin = 80; 
	
	long mR = dMax;
	long mG = dMax;
	long mB = dMax;	
	//
	if ( dV / dY < 0){
		// alles gut 		
	}
	else if (dV / dY < 1)
	{
		// white -> Yellow 0-255 white -> yellow
		//set BK color AAA
		//unsigned int j = m_Plot[i].m_stats[2].dValue * 10;
		mB = (long)(dMax - dMin * (dV / dY));
		//log(val) / log(1000) * 512;   
		// 0-255 white -> yellow,   256-512  yellow -> red
	} else if (dV / dR < 1){
		//yellow -> red 256-512  
		//col = (col < 256) ? (((255 - col) << 16) + 0x0000ffff) : (((512 - col) << 8) + 0x000000ff);
		mG = (long)(dMax - dMin * dV / dY);
		mB = dMin;
	}
	else {
		// Pure Red;
		mB = dMin;
		mG = dMin;
	}
	return mR + (mG << 8) + (mB << 16) ;
}

void __fastcall CMainFrame::myReCalImgMetrix(RECT &irr)
{
	PVnLeftX = 3; // 5
	const int nRightX = 3;  // 32
	PVnTopY = 3;	// 5
	const int nBottomY = 24; // 100
	//RECT irr; GetClientRect(&irr);//GetWindowRect(&irr);
	PVnXX = irr.right - irr.left - PVnLeftX - nRightX;
	PVnYY = irr.bottom - irr.top - PVnTopY - nBottomY;

//PVnWidth, PVnHeight;
//double PVdRX, PVdRY;
}
// ---------------------------------------------------------------------------
// Draws the outlines of the 48 ROI pairs (left / right pole window).
// Nothing is written into the image buffer any more.
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// ROI outline overlay: one rectangle per pole window (left and right half of
// every well), scaled from image coordinates to the displayed image.
// ---------------------------------------------------------------------------
void CMainFrame::drawRoiOverlay(CDC* pdc, int nLeftX, int nTopY, int nXX, int nYY, int nW, int nH)
{
	if (pdc == NULL || roiPixOffset == NULL || nW <= 0 || nH <= 0) return;

	double dRX = (double)nXX / (double)nW;
	double dRY = (double)nYY / (double)nH;

	CBrush brush(RGB(0, 0, 0));
	CBrush* pOldBrush = pdc->SelectObject(&brush);

	for (int i = 0; i < nWell; i++) {
		int x0 = nWellXY[i][0];
		int y0 = nWellXY[i][1];

		CRect r;
		// left pole window
		r.SetRect((int)(x0 * dRX + nLeftX), (int)(y0 * dRY + nTopY),
			(int)((x0 + roiCols) * dRX + nLeftX), (int)((y0 + roiRows) * dRY + nTopY));
		pdc->FrameRect(&r, &brush);
		// right pole window
		r.SetRect((int)((x0 + roiCols) * dRX + nLeftX), (int)(y0 * dRY + nTopY),
			(int)((x0 + 2 * roiCols) * dRX + nLeftX), (int)((y0 + roiRows) * dRY + nTopY));
		pdc->FrameRect(&r, &brush);
	}

	pdc->SelectObject(pOldBrush);
}

// ---------------------------------------------------------------------------
// ROI preview (toggled by a left click / the menu).  The live image is blitted
// into the client area, then the ROI outlines and the pole markers are drawn on
// top with GDI - the camera buffer itself is never modified.
// ---------------------------------------------------------------------------
void CMainFrame::drawROIs(bool bBK)
{	//bBK = false
	if(bBK)		// this call is to erase the BK
	{
		CDC *pdc = GetDC();
		if (pdc == NULL)return;
		RECT irr;
		GetClientRect(&irr);
		pdc->FillSolidRect(3, 3, irr.right - irr.left-6, irr.bottom - irr.top-3-24, RGB(255,255,255)); // this will not immediately update the screen
		ReleaseDC(pdc);
		return;
	}
	if (nDrawROIs > 0)	// skip some user drawing
	{
		nDrawROIs--;
		return;
	}

	// ---------------------------------------------------------------------
	// ROI outlines are drawn with GDI (see drawRoiOverlay below) instead of
	// writing 255 into the camera buffer.  The old version modified the image
	// that was analysed and saved, which tied the result to the display.
	// ---------------------------------------------------------------------
	const bool bStrech = true;
	const bool bFill = true;
	const int nLeftX = 3; // 5
	const int nRightX = 3;  // 32
	const int nTopY = 3;	// 5
	const int nBottomY = 24; // 100
	CDC *pdc = GetDC();
	if (pdc == NULL)return;
	CDC pdcM;
	pdcM.CreateCompatibleDC(pdc);
	//
	bmpPreView.CopyImage(m_image);
	//
	HGDIOBJ hOld = pdcM.SelectObject(bmpPreView); // //HBITMAP hBMP = bmp;
	int nXX, nYY, nWidth, nHeight; nHeight = bmpPreView.GetHeight(); nWidth = bmpPreView.GetWidth();
	if (bStrech)
	{
		RECT irr;
		
		GetClientRect(&irr);
		nXX = irr.right - irr.left - nLeftX - nRightX;
		nYY = irr.bottom - irr.top - nTopY - nBottomY;
		if (!bFill)
		{
			double dRR = double(bmpPreView.GetHeight()) / double(bmpPreView.GetWidth());
			if (dRR*double(nXX) > double(nYY)){
				nXX = (int)(double(nYY) / dRR + 0.0005);
			}
			else
			{
				nYY = (int)(dRR * double(nXX) + 0.0005); //nYY = dRR*double(nXX) + 0.0005;
			}

		}
		pdc->StretchBlt(nLeftX, nTopY, nXX, nYY, &pdcM, 0, 0, nWidth, nHeight, SRCCOPY);
	}
	else
		pdc->BitBlt(nLeftX, nTopY, nWidth, nHeight, &pdcM, 0, 0, SRCCOPY);
	//
	// ROI outlines (drawn, not burned into the image)
	if (bStrech)
		drawRoiOverlay(pdc, nLeftX, nTopY, nXX, nYY, nWidth, nHeight);
	else
		drawRoiOverlay(pdc, nLeftX, nTopY, nWidth, nHeight, nWidth, nHeight);
	//

	//InvalidateRect(NULL, FALSE);
	pdcM.SelectObject(hOld); // recover/replace, this step is for deleting pdcM using
	pdcM.DeleteDC();
	if ((mskEHM & MY_SHOW_OBJ_KASK) != 0 || (mskEHM & MY_DSP_POLE) == MY_DSP_POLE)
	{
		if (bStrech)
			myDrawTag(pdc->m_hDC, nLeftX, nTopY, nXX, nYY, nWidth, nHeight);
		else
			myDrawTag(pdc->m_hDC, nLeftX, nTopY, nWidth, nHeight, nWidth, nHeight);
	}
	ReleaseDC(pdc);

}

int __fastcall myD2I(const double d)
{
	return (int)(d + 0.5);
}

void __fastcall myDrawFrame(HDC &hdc, HBRUSH &brush, const double dX, const double dY, const double exdW, const double exdH, const double dType, const double dCC, const double dCC2)
{
	RECT irr;
	//double dX = dRX * nX + nLeftX;
	//double dY = dRY * nY + nTopY;
	SetRect(&irr, myD2I(dX), myD2I(dY), myD2I(dX + exdW), myD2I(dY + exdH)); // Right angle triangle btw.	
	int cc = myD2I(abs(dCC) * 255) & 0xff;
	if (abs(dType - 1) < 1e-7 && dCC > 0.1 && dCC2 > 0.1) {
		cc = 0x0000ff00 | (0xff - cc);
	}
	else{
		cc = 0x0000ff | (cc << 16) | (cc << 8); // Green, Blue, Red
	}
	::SetDCBrushColor(hdc, cc);
	FrameRect(hdc, &irr, brush);
}

// No support for other values rather than 13
#define	MY_CYC_P13		13
#define	MY_2PI			6.283185307179586476925286766559
#define MY_COS_30		0.86602540378443864676372317075294

typedef struct _MY_dPOINT
{
	double  x;
	double  y;
}MY_dPOINT;

void __fastcall myCycle_12P(MY_dPOINT *sP13, const double dR = 7, const double dRX = 1, const double dRY = 1)
{
	double dRRX = dR * dRX; double dRRY = dR * dRY;
	sP13[0].x = 0;							sP13[0].y = dRRY;
	sP13[1].x = 0.5 * dRRX;					sP13[1].y = MY_COS_30 * dRRY;
	sP13[2].x = MY_COS_30 * dRRX;			sP13[2].y = 0.5 * dRRY;

	sP13[3].x = dRRX;						sP13[3].y = 0;
	sP13[4].x = sP13[2].x;					sP13[4].y = -sP13[2].y;
	sP13[5].x = sP13[1].x;					sP13[5].y = -sP13[1].y;

	sP13[6].x = 0;							sP13[6].y = -sP13[0].y;
	sP13[7].x = -sP13[1].x;					sP13[7].y = -sP13[1].y;
	sP13[8].x = -sP13[2].x;					sP13[8].y = -sP13[2].y;

	sP13[9].x = -sP13[3].x;					sP13[9].y = 0;
	sP13[10].x = -sP13[2].x;				sP13[10].y = sP13[2].y;
	sP13[11].x = -sP13[1].x;				sP13[11].y = sP13[1].y;

	sP13[12] = sP13[0];
}
void __fastcall myMoveToXY(const MY_dPOINT *sP, POINT *sP1, const int n, const double dX, const double dY)
{
	for (int i = 0; i < n; i++){
		sP1[i].x = myD2I(sP[i].x + dX); sP1[i].y = myD2I(sP[i].y + dY);
	}
}
void __fastcall myCycle_XY(HDC hdc, const double dX, const double dY, const MY_dPOINT *sP0)
{
	POINT sP1[MY_CYC_P13];
	myMoveToXY(sP0, sP1, MY_CYC_P13, dX, dY);
	Polyline(hdc, sP1, MY_CYC_P13);
}

// ---------------------------------------------------------------------------
// Draws the detected pole positions (12-gon markers) and, when enabled, the
// coloured boxes of the MED2 detection area.
//   nLeftX/nTopY  position of the image in the client area
//   nXX/nYY       size of the displayed image, nW/nH size of the image in pixel
// ---------------------------------------------------------------------------
void __fastcall CMainFrame::myDrawTag(HDC hdc, int nLeftX, int nTopY, int nXX, int nYY, int nW, int nH)
{
	double dRX = (double)nXX / nW;
	double dRY = (double)nYY / nH;
	// pole position
	if ((mskEHM & MY_DSP_POLE) == MY_DSP_POLE)
	{
		MY_dPOINT sP[MY_CYC_P13]; myCycle_12P(sP, 7, dRX, dRY);
		HPEN pPenOld = (HPEN)::SelectObject(hdc, ::GetStockObject(DC_PEN));
		unsigned long colorSave = ::SetDCPenColor(hdc, RGB(0, 0, 0));
		if ((mskEHM & MY_NEW_METHOD_DOING) != 0)
			::SetDCPenColor(hdc, 0x00ff00ff);
		else
			::SetDCPenColor(hdc, 0x0000ff);
		for (int i = 0; i < 48; i++)
		{
			myCycle_XY(hdc, dWellPoleXY[i][0] * dRX + nLeftX, dWellPoleXY[i][1] * dRY + nTopY, sP);
			myCycle_XY(hdc, dWellPoleXY[i][2] * dRX + nLeftX, dWellPoleXY[i][3] * dRY + nTopY, sP);
		}
		::SetDCPenColor(hdc, colorSave);
		::SelectObject(hdc, pPenOld);
	}
	// Method2 detect area
	if ((mskEHM & MY_SHOW_OBJ_KASK) != 0)
	{
		if (eFit->isINIT_OK())
		{
			HBRUSH brush = (HBRUSH)::GetStockObject(DC_BRUSH);
			unsigned long colorSave = ::SetDCBrushColor(hdc, RGB(0, 0, 0));

			double exdW = MY_CUT_IMAGE_X * dRX;
			double exdH = MY_CUT_IMAGE_Y * dRY;
			for (int i = 0; i < 48; i++)
			{
				myDrawFrame(hdc, brush, dRX * eFit->nXXYY[i][4] + nLeftX, dRY * (eFit->nXXYY[i][5] + 1) +  nTopY, exdW, exdH, eFit->preVal[i][0], eFit->preVal[i][1], eFit->preVal[i][2]);
				myDrawFrame(hdc, brush, dRX * eFit->nXXYY[i][6] + nLeftX, dRY * (eFit->nXXYY[i][7] + 1) + nTopY, exdW, exdH, eFit->preVal[i][0], eFit->preVal[i][2], eFit->preVal[i][1]);
			}

			::SetDCBrushColor(hdc, colorSave);
		}
	}
}

// in the h file in class CMainFrame, put function define, instead calcDistance using calcDistanceP for % top some pixels
//in the main file include math
#include <math.h>

inline double mySquare(const double d) {
	return d * d;
}

// ---------------------------------------------------------------------------
// Measures the 48 pole distances of the current image.
//
//   MED2 (mskEHM & MY_NEW_METHOD_MASK, default):
//       eFit->myANA_48() fits an asymmetric 2-D Gaussian to each of the 96 pole
//       windows (8 threads, my48WellFF_vF.dll) and returns 48 distances in
//       pixel.  Requires a successful calibration (myCal_1()).
//   MED1 (fallback):
//       myGetImgXY_iW() twice per well (left/right half) -> weighted centroid of
//       the brightest pixUse% pixels; the distance is the Euclidean distance of
//       the two centroids in pixel.
//
// A pole that cannot be measured yields 0.0.  The value is stored in the raw
// trace (the .csv stays numeric, 0.0 = failed) but flagged invalid so it never
// creates a phantom contraction.
// ---------------------------------------------------------------------------
double CMainFrame::calcDistanceP()
{
	const unsigned char* pPixImg = (unsigned char*)m_image.GetBuffer();	
	
	bool bRawXY = ((mskEHM & MY_DSP_POLE_ENABLE) != 0);

	if ((mskEHM & MY_NEW_METHOD_MASK) != 0 && eFit->isINIT_OK())  // method 2, new method
	{
		// BUGFIX: dOut was uninitialised; if myANA_48() returns 0 (frame not
		// analysed, e.g. out of memory) the loop below wrote garbage distances.
		double dOut[48] = { 0.0 };
		int nIDC;
		if (bRawXY)
		{
			myOBJ48_Tag *pFrame = NULL;
			nIDC = eFit->myANA_48(pPixImg, dOut, false, &pFrame, MY_NO_DEL_ANA);
			if (nIDC > 0 && pFrame != NULL)
				eFit->myGetRaw(pFrame, (double *)dWellPoleXY);
		}
		else{
			nIDC = eFit->myANA_48(pPixImg, dOut);
		}
		double dT = m_time.get();
		for (int i = 0; i < nWell; i++) {
			// 0.0 == failed measurement; it is stored in the .csv but flagged
			// as invalid so that it can never create a phantom contraction
			m_trace[i].put(dOut[i], dT, dOut[i] > 0.0);
		}

		mskEHM |= MY_NEW_METHOD_DOING;
	}
	else   // method 1, old one
	{
		int n = (int)((double)nRoiPix * pixUse + 0.5); // number of pixels from high intensity needed, default is 2%
		double dT = m_time.get();
		for (int i = 0; i < nWell; i++) {
			//int iRow = i / nColCount; //for (iRow = 0; iRow < nRowCount; iRow++) iWell0 = iRow*nColCount; iWell = iWell0 + iCol;
			//int iCol = i % nColCount; //for (int iCol = 0; iCol < nColCount; iCol++) 
			double dXL, dYL, dXR, dYR;
			unsigned char unTHL = myGetImgXY_iW(pPixImg, i, n, dXL, dYL);
			unsigned char unTHR = myGetImgXY_iW(pPixImg + roiCols, i, n, dXR, dYR);
			//
			pPixThreshL[i] = unTHL;
			pPixThreshR[i] = unTHR;
			//
			if (bRawXY){
				dWellPoleXY[i][0] = dXL + nWellXY[i][0]; dWellPoleXY[i][1] = dYL + nWellXY[i][1]; dWellPoleXY[i][2] = dXR + nWellXY[i][0] + roiCols; dWellPoleXY[i][3] = dYR + nWellXY[i][1];
			}
			double dist = (unTHL < pixThresh) ? 0.0 : sqrt(mySquare(dXR + roiCols - dXL) + mySquare(dYR - dYL));
			//printf("dist %.1f XYL=(%.1f, %.1f) XYR=(%.1f, %.1f).\n", dist, dXL, dYL, dXR, dYR); 
			// BUGFIX: the old code overwrote the camera buffer here (it cast the
			// const image pointer to non-const) to blank the background for the
			// display.  That changed the data that was analysed and saved.
			m_trace[i].put(dist, dT, dist > 0.0);
		}
		mskEHM &= ~MY_NEW_METHOD_DOING;
	}

	if (bRawXY)
	if ((mskEHM & MY_DSP_POLE_OK) == 0)
		mskEHM |= MY_DSP_POLE_OK;

	myNewMethodDSPCheck();  // Status "New" or "Old" method

	return 0;
}
void __fastcall CMainFrame::myNewMethodDSPCheck(void)
{
	// check display	
	CStatusBarCtrl &m_wndSBC = m_wndStatusBar.GetStatusBarCtrl();
	int nType;
	int nLength = m_wndSBC.GetTextLength(1, &nType);
	bool bSet = false;
	bool bNew = ((mskEHM & MY_NEW_METHOD_DOING) != 0);
	if (nLength >= 19)bSet = true;
	else{
		if (nLength == 0)bSet = true;
		else{
			wchar_t wStr[20];
			int nTextLength = m_wndSBC.GetText(wStr, 1, &nType);
			if (nTextLength > 3){
				if (bNew && wStr[3] == L'1' || !bNew && wStr[3] == L'2')
					bSet = true;
			}
			else bSet = true;
		}
	}
	if (bSet){
		m_wndSBC.SetText(bNew ? L"MED2" : L"MED1", 1, SBT_NOBORDERS);
	}

}
// ---------------------------------------------------------------------------
// MED1 pole centre: intensity weighted centroid of the brightest pixels of one
// ROI half.
//
// n is the number of pixels taken from the top of the histogram (pixUse% of the
// ROI).  Walking the 256 bins downwards until n pixels are collected gives the
// intensity threshold ucTH; every pixel at or above it contributes to the
// centroid, weighted with its intensity.  Because 2-5 % of a 12 mm^2 ROI already
// excludes the background, no explicit background subtraction is needed.
//
// pMEM   points at the left (or right) half of the ROI of well iW
// dX, dY returns the centroid relative to the ROI origin [px]
// return value is the threshold ucTH, used by the caller as a validity gate
// ---------------------------------------------------------------------------
unsigned char __fastcall CMainFrame::myGetImgXY_iW(const unsigned char* pMEM, const int iW, const int n, double& dX, double& dY)
{
	int xBin[256] = { 0 };
	int yBin[256] = { 0 };
	int nBin[256] = { 0 };
	const unsigned char* pImgXY0 = pMEM + roiPixOffset[iW]; //roiPixOffsetY[iRow] + roiPixOffsetX[iCol];
	//int nLenX = (roiCols >> 1);
	for (int j = 0; j < roiRows; j++) {
		for (int i = 0; i < roiCols; i++) {
			unsigned char cOne = pImgXY0[i];
			nBin[cOne]++; xBin[cOne] += i; yBin[cOne] += j;
		}
		pImgXY0 += imageWidth;
	}
	double dS = 0; dX = dY = 0; 
	unsigned char ucTH = 0;
	int m = 0;
	for (int i = 255; i >= 0; i--) {
		int j;
		if ((j = nBin[i]) > 0) {
			dS += j * i; dX += xBin[i] * i; dY += yBin[i] * i; m += nBin[i];
			if (m >= n) { ucTH = i; break; };
		}
	}
	if (dS > 0) {
		dS = 1 / dS; dY *= dS; dX *= dS;
	}
	return ucTH;
}



double CMainFrame::simulateDistance()
{
	for (int i = 0; i < nWell; i++) 
		m_trace[i].put(3.9 * pix2mm - pow(sin(m_time.get() + i), 12) + (double)rand() / RAND_MAX, m_time.get());
	return 0.0;
}

long long int CMainFrame::calcImageSum()
{
	//
	//double dStart = (double)(clock()) / (double)CLOCKS_PER_SEC * 1000;
	long long int Sum=0;
	//
	
	uint8_t* pPixImg = (uint8_t*) m_image.GetBuffer();
	int j = (int)(m_image.GetWidth() * m_image.GetHeight());
	
	for (int i = 0; i < j; i++)
		Sum += pPixImg[i];
	//for (int i = 0; i < m_image.GetWidth() * m_image.GetHeight(); i++)
	//	Sum = Sum + pPixImg[i];
	
	return Sum;
}

// ---------------------------------------------------------------------------
// Writes the raw distance traces as CSV: one row per frame, one column per well
// in the order A1..A8? no - the well order of InitROIs() (row A..H, column 1..6).
//
//   column 0        time in s, relative to the first written sample
//   column 1..48    distance in pixel, 0.00 = failed measurement
//
// No header line: the file is read numerically by the database parser.  saveTime
// limits the export to the last saveTime seconds (saveTime < 0 exports all).
// ---------------------------------------------------------------------------
void CMainFrame::writeTraces(CString fName){
	CStringA safName = fName;
	const char* sfName = safName;
	//
	printf("Write Traces to %s, save last %.1f seconds\n", sfName, saveTime);
	//
	if (m_trace == NULL || m_time.NELE() < 1) {
		printf("writeTraces: no data\n");
		return;
	}
	//
	if (m_time.NELE() != m_trace[0].rawTrace.NELE()) {
		// keep the file free of text, just report the problem
		printf("writeTraces ERROR: size of time (%d) and trace (%d) differ\n",
			m_time.NELE(), m_trace[0].rawTrace.NELE());
		return;
	}

	FILE* pFile = NULL;
	if (fopen_s(&pFile, sfName, "w") != 0 || pFile == NULL) {
		MessageBox(L"Failed to open ", fName, MB_OK);
		return;
	}

	double lastTime  = m_time.getLast();
	double firstTime = m_time.getFirst();
	double timeRange = lastTime - firstTime;
	double startTime = firstTime;
	//
	// saveTime < 0 means "save everything"
	if (saveTime >= 0.0) {
		if (saveTime < timeRange) {
			startTime = lastTime - saveTime;
		}
		else {
			printf("writeTraces: can only save %12.4f of %12.4f seconds\n", timeRange, saveTime);
		}
	}

	// Chronological output (oldest -> newest sample).  The old version wrote
	// two loops around the ring index and skipped the newest sample when the
	// measurement was shorter than the ring buffer.
	const int nBuf   = m_time.size();
	const int nVal   = m_time.NVAL();
	const int nFirst = m_time.firstEle();
	for (int n = 0; n < nVal; n++) {
		int idx = (nFirst + n) % nBuf;
		double t = m_time.buf_[idx];
		if (t < startTime) continue;
		fprintf(pFile, "%12.4f", t - startTime);
		for (int i = 0; i < nWell; i++)
			fprintf(pFile, ", %8.2f", m_trace[i].rawTrace.buf_[idx]);
		fprintf(pFile, "\n");
	}
	//
	fclose(pFile);
	//
	printf("Done writing Traces\n");
}





void CMainFrame::saveTraceStats(CString fName)
{
	CStringA safName = fName;
	const char* sfName = safName;
	FILE* pFile = NULL;
	while (1) {
		if (fopen_s(&pFile, sfName, "w") != 0) //FILE* pFile = fopen_s(sfName, "w");
		{
			MessageBox(L"Failed to open ", fName, MB_OK); break;
		}
		if (pFile == NULL) MessageBox(L"Failed to open ", fName, MB_OK);
		else {
			//
			for (int i = 0; i < nWell; i++) {
				fprintf(pFile, " %.0f, ", (double)i + 1);
				fprintf(pFile, " %8.3f, %8.3f,", m_trace[i].slowTrace.AVG(), m_trace[i].slowTrace.DEV());
				fprintf(pFile, " %8.3f, %8.3f, %d\n", m_trace[i].slowTrace.MIN(), m_trace[i].slowTrace.MAX(), m_trace[i].getPeakN());
			}
		}
		break;
	}
	if (pFile != NULL)
		fclose(pFile);
}


// ---------------------------------------------------------------------------
// Per-well statistics as XML (<measurement>.stats.xml).
//
// All values are in pixel unless stated otherwise; peak values are relative to
// the baseline (0..1).  nFail counts the samples with distance 0.0, i.e. frames
// in which at least one pole could not be measured.
// ---------------------------------------------------------------------------
void CMainFrame::writeStats(CString fName){
	//printf("writeStats to %s\n", (CStringA)  fName);
	Xml Xml(fName);
	//
	Xml.openElement(L"Statistics"); 
	//
	for (int i = 0; i < nWell; i++)
	{
		//
		Xml.openElement( sWell.GetAt(i) );
		//		
		Xml.print(L"nPeak", L"%.0f", (long) m_trace[i].getPeakN());
		// Peak specific data
		if (m_trace[i].getPeakN() > 0){
			Xml.print(L"meanPeakHeight",  L"%.3f", m_trace[i].getPeakAvg()); 
			Xml.print(L"stdevPeakHeight", L"%.3f", m_trace[i].getPeakDev());
			Xml.print(L"skewPeakHeight",  L"%.3f", m_trace[i].getPeakSkew());
			Xml.print(L"kurtPeakHeight",  L"%.3f", m_trace[i].getPeakKurt());
			Xml.print(L"minPeakHeight",   L"%.3f", m_trace[i].getPeakMin());
			Xml.print(L"maxPeakHeight",   L"%.3f", m_trace[i].getPeakMax());
			//
			Xml.print(L"meanRR",          L"%.3f", m_trace[i].getRRAvg());
			Xml.print(L"stdevRR",         L"%.3f", m_trace[i].getRRDev());
			Xml.print(L"minRR",           L"%.3f", m_trace[i].getRRMin());
			Xml.print(L"maxRR",           L"%.3f", m_trace[i].getRRMax());
			//
			Xml.print(L"SNR",             L"%.3f", m_trace[i].getSNR());
		}

		Xml.print(L"pixThreshL", L"%.0f", pPixThreshL[i], CString("Threshold ROI left Pole"));
		Xml.print(L"pixThreshR", L"%.0f", pPixThreshR[i], L"Threshold ROI right Pole");
		// nFail counts the samples with distance 0.0 (failed measurement)
		Xml.print(L"nFail",      L"%.0f", (double)m_trace[i].getFailN(), L"Failed measurements (dist == 0)");
		//write Mean Baseline as slowTrace.MAX
		Xml.print(L"baseline",   L"%.3f", m_trace[i].getBaseline(), L"distance in pixel");
		Xml.print(L"noise",      L"%.3f", sqrt(m_trace[i].getNoiseAvg()), L"sigma in pixel");

		
		Xml.print(L"traceN",          L"%.0f", m_trace[i].slowTrace.NVAL());
		Xml.print(L"traceAvg",        L"%.3f", m_trace[i].slowTrace.AVG());
		Xml.print(L"traceDev",        L"%.3f", m_trace[i].slowTrace.DEV());
		Xml.print(L"traceSkew",       L"%.3f", m_trace[i].slowTrace.skewness());
		Xml.print(L"traceKurt",       L"%.3f", m_trace[i].slowTrace.kurtosis());
		// an empty slow trace (all measurements failed) must not produce +/-inf
		Xml.print(L"traceMin",        L"%.3f", (m_trace[i].slowTrace.NVAL() > 0) ? m_trace[i].slowTrace.MIN() : 0.0);
		Xml.print(L"traceMax",        L"%.3f", (m_trace[i].slowTrace.NVAL() > 0) ? m_trace[i].slowTrace.MAX() : 0.0);
		
		Xml.closeElement();
	}
	Xml.closeElement();
	Xml.close();
	printf("Done writing Stats\n");
}


// ---------------------------------------------------------------------------
// Peak detection for all wells.
//
// A contraction *shortens* the pole distance, so a peak is a local *minimum* of
// the filtered distance (see trace::findPeak()).  When a peak is accepted the
// plot gets its timing/height markers.
// ---------------------------------------------------------------------------
void CMainFrame::findPeaks()
{
	//
	for (int i = 0; i < nWell; i++) {
		if (m_trace[i].findPeak()){
			//printf("findPeaks: %d Height %.3f RR %.3f Noise %.2f time %.1f curTime %.1f\n", 
			//	i, m_trace[i].peakAbs.get(), m_trace[i].peakRR.get(), m_trace[i].noise.mean()*100, m_trace[i].peakAbs.getTime(), timestamp);
			//
			m_Plot[i].AddPoint(1, *m_trace[i].peakAbs.getTimePtr(), *m_trace[i].peakAbs.getPtr());
			//
			m_Plot[i].m_stats[1].dValue = m_trace[i].getRR();
			m_Plot[i].m_stats[2].dValue = m_trace[i].getPeak()*100;
			m_Plot[i].m_stats[3].dValue = m_trace[i].getBaseline() / pix2mm;
			m_Plot[i].m_stats[4].dValue = m_trace[i].getSNR();
		}
	}
}

// ---------------------------------------------------------------------------
// Initialises the Arduino stimulation board: finds the COM port, identifies the
// device by its name ("LightStimulator"), switches the stimulation off and sets
// the optional stimulation interval (RR).
// ---------------------------------------------------------------------------
bool CMainFrame::InitStimulationBoard()
{
	bool bOK = false;
	while (1){
		long long int Sum_On, Sum_Off;
		CString outFileImg;
		CString sTmp;
		//
		//first check USB communication to board
		if (!stimulationBoard.initialize()) {
			// The board is only required for stimulation / UV control.  With
			// bStimulate = 0 (camera-only acquisition, e.g. a data-flow test)
			// continue without it instead of blocking in a modal dialog.
			if (bStimulate) {
				sTmp.Format(L"Failed to initialize Stimulation Board on port %d", stimulationBoard.portNum);
				MessageBoxW(sTmp, L"Abort", MB_OK | MB_ICONWARNING);
			}
			else {
				printf("No stimulation board found - continuing without UV/stimulation\n");
			}
			break;
		}
		//
		//bExternalTrigger
		int nStim = stimulationBoard.setStimulation(0);
		bExternalTrigger = false;
		bStimulationBoardOK = true;

		stimulationBoard.write("q\0", 2); //bQuiet

		bool bThorough = false;

		if (bThorough) {
			stimulationBoard.setUV(1, bUvFlash, m_camera->ExposureTime());
			m_camera->Open();
			// Grab some images for demonstration.
			m_camera->GrabOne(5000, m_ptrGrabResult);
			m_image.AttachGrabResultBuffer(m_ptrGrabResult);
			Sum_On = calcImageSum();
			outFileImg = parameters.ExportPath() + L"\\uvOn.bmp";
			//m_image.Save(ImageFileFormat_Bmp, ((CStringA)outFileImg).GetString()); 
			m_image.Release();
			//UV Off
			stimulationBoard.setUV(0);
			//
			m_camera->GrabOne(5000, m_ptrGrabResult);
			m_image.AttachGrabResultBuffer(m_ptrGrabResult);
			Sum_Off = calcImageSum();
			outFileImg = parameters.ExportPath() + L"\\uvOff.bmp";			

			m_image.Release();

			double IO_ratio = (double)(Sum_On - Sum_Off) / Sum_On;
			//
			if (Sum_On < 1 || IO_ratio < 0.8)
			{
				wchar_t buffer[256];
				swprintf_s(buffer, 256, L"Sum Off %lld On %lld ratio %f\ncheck %ls", Sum_Off, Sum_On, IO_ratio, parameters.ExportPath().operator LPCWSTR());
				MessageBoxW(buffer, L"Failed to test UV Light", MB_OK | MB_ICONWARNING);
				bOK = false;
			}
			m_ptrGrabResult.Release();
			m_camera->Close();
		}
		//
		if (rrVal > 0)
			stimulationBoard.RR(rrVal);
		else
			stimulationBoard.setStimulation(0);

		bOK = true; break;
	}
	return bOK;
}



// ---------------------------------------------------------------------------
// Initialises pylon and finds the first camera.  If no device is found the user
// is asked to plug the camera in and may retry.
// ---------------------------------------------------------------------------
CTlFactory * CMainFrame::InitTransportLayer() {
	bool bReturn = false;
	CTlFactory* tlFactory;
	PylonInitialize();
	DeviceInfoList_t devices;
	//check for devices
	while (1) {
		tlFactory = &CTlFactory::GetInstance();
		//Checks whether or not the camera is plugged in the device.
		if (tlFactory->EnumerateDevices(devices) == 0)
		{
			int Mbox = MessageBox(L"Please plug in the camera and click 'Retry'.", L"Camera not detected.", MB_RETRYCANCEL | MB_ICONERROR);
			if (Mbox == IDRETRY)
				continue;
			else if (Mbox == IDCANCEL) 
				break;			
			else
				break;
		}
		break;
	}
	return tlFactory;
}



// ---------------------------------------------------------------------------
// One-time camera setup.  Order matters for some nodes (offsets/width/height):
//   device detection -> open -> binning -> buffers -> frame rate -> timestamps
//   -> gain/exposure/pixel format -> colour balance -> flash line -> ROI
//
// Width/Height/Offset are limited to the sensor size; the camera may round the
// offsets to its increment.  cameraClock is the tick frequency of the camera
// timestamps (was assumed to be 1 GHz before) and is needed by analyzeFrame().
// Returns FALSE if no device could be created.
// ---------------------------------------------------------------------------
bool CMainFrame::InitCamera()
{
	bool bReturn = false;
	CTlFactory* tlFactory = NULL;
	
	printf("Initialize Transport Layer\n");

	try {
		tlFactory = InitTransportLayer();
	}
	catch (const std::exception &ex) {
		printf("InitTransportLayer failed: %s\n", ex.what());
	}
	if (tlFactory == NULL) {
		printf("InitCamera: no transport layer\n");
		return false;
	}

	Pylon::CDeviceInfo info;
	try {
		m_camera = new Pylon::CBaslerUniversalInstantCamera(tlFactory->CreateFirstDevice(info));
	}
	catch (const std::exception &ex) {
		printf("CreateFirstDevice failed: %s\n", ex.what());
		m_camera = NULL;
		return false;
	}
	if (m_camera == NULL) return false;

	//SetGenICamLogConfig(getenv("TMP"));

	bCameraEvent = false;
	// Camera event processing must be activated first, the default is off.
	m_camera->GrabCameraEvents = true;

	//pEventHandler = new CSampleCameraEventHandler;

//m_camera->RegisterCameraEventHandler(pEventHandler, "EventExposureEndData", eMyExposureEndEvent, RegistrationMode_ReplaceAll, Cleanup_Delete, CameraEventAvailability_Optional); //RegistrationMode_ReplaceAll,RegistrationMode_Append
//
	m_camera->Open();
	// Get camera device information.
	printf("Camera Device Information\n=========================\n");
	printf("Vendor            : %s\n", m_camera->DeviceVendorName.GetValue().c_str());
	printf("Model             : %s\n", m_camera->DeviceModelName.GetValue().c_str());
	printf("Firmware version  : %s\n", m_camera->DeviceFirmwareVersion.GetValue().c_str());
	printf("Default settings\n==================\n");
	printf("Gain              : %.1f\n", m_camera->Gain.GetValue());
	printf("Exposure time     : %.1f\n", m_camera->ExposureTime.GetValue());
	printf("FPS      was      : %.1f\n", m_camera->AcquisitionFrameRate.GetValue());
	printf("MaxNumBuffer      : %d\n", m_camera->MaxNumBuffer.GetValue());
	printf("MaxNumGrabResults : %d\n", m_camera->MaxNumGrabResults.GetValue());
	printf("NumEmptyBuffers   : %d\n", m_camera->NumEmptyBuffers.GetValue());
	printf("GrabLoopPriority  : %d\n", m_camera->GrabLoopThreadPriority.GetValue());
	printf("IntGEPriority     : %d\n", m_camera->InternalGrabEngineThreadPriority.GetValue());
	printf("pixelFormat       : %d\n", m_camera->PixelFormat.GetValue());

	//crashes for cameras w/Out binnint
	// 
	if (parameters.BinningFactor()>1) {
		try {
			printf("check for binning\n");
			printf("binningHorizontal : %d\n", m_camera->BinningHorizontal.GetValue());
			printf("binningVertical   : %d\n", m_camera->BinningVertical.GetValue());

			m_camera->BinningHorizontal.SetValue(parameters.BinningFactor());
			m_camera->BinningVertical.SetValue(parameters.BinningFactor());
			m_camera->BinningHorizontalMode.SetValue(BinningHorizontalMode_Sum);
			m_camera->BinningVerticalMode.SetValue(BinningVerticalMode_Sum);
		}
		catch (std::exception ex) {
			wchar_t wStr[100];
			mbstowcs(wStr, ex.what(), 99);
			MessageBox(wStr, L"Binning failed");
		}
	}
	// Grab buffer depth: independent of the video ring.  At least 10 frames so
	// that a slow analysis does not immediately drop frames.
	int nMaxBuf = parameters.ImageBuffer();
	if (nMaxBuf < 10) nMaxBuf = 10;
	if (nMaxBuf > 200) nMaxBuf = 200;
	m_camera->MaxNumBuffer.SetValue(nMaxBuf);

	// number of frames kept for the video recording (see addFrameBuffer())
	imageStackSize = parameters.ImageBuffer();
	if (imageStackSize < 1 || imageStackSize > 5000) imageStackSize = 1;

	// timestamp tick frequency of the camera (the old code assumed 1 GHz)
	try {
		// pylon 12 no longer exposes this as a camera class member; read the
		// GenApi node so the code works with pylon 7 ... 12.
		CIntegerPtr tickFreq(m_camera->GetNodeMap().GetNode("TimestampTickFrequency"));
		if (tickFreq.IsValid())
			cameraClock = (uint64_t)tickFreq->GetValue();
	}
	catch (...) {
		cameraClock = parameters.CameraClock();
	}
	// Sanity check: a real timestamp tick frequency is between 1 MHz and 1 THz.
	// Some pylon 12 builds return a meaningless value for this node, which
	// would turn every timestamp into ~0 s and make the CSV time column empty.
	if (cameraClock < 1000000ULL || cameraClock > 1000000000000ULL)
		cameraClock = parameters.CameraClock();
	if (cameraClock == 0) cameraClock = parameters.CameraClock();
	if (cameraClock == 0) cameraClock = 1000000000ULL;   // 1 GHz fallback
	parameters.CameraClock((int)cameraClock);

	m_camera->AcquisitionFrameRateEnable.SetValue(true);
	m_camera->AcquisitionFrameRate.SetValue(parameters.FrameRate());
	parameters.FrameRate(m_camera->AcquisitionFrameRate.GetValue());
	//
	printf(" FPS      is      : %.1f\n", parameters.FrameRate());
	printf(" MaxNumBuffer     :  %d\n", m_camera->MaxNumBuffer.GetValue());
	printf(" CameraClock      : %llu\n", (unsigned long long)cameraClock);

	//cout << "MaxNumBuffer  : " <<  m_camera->MaxNumBuffer.SetValue(c_countOfImagesToGrab);

	try
	{
		m_camera->EventSelector = EventSelector_ExposureEnd; //AAA
		// Enable it.
		m_camera->EventNotification = EventNotification_On;//EventNotification_GenICamEvent //AAA
		bCameraEvent = true;
	}
	catch (...)
	{
		bCameraEvent = false;
	}

	printf("Width    : %d\n", m_camera->Width.GetValue());
	printf("Height   : %d\n", m_camera->Height.GetValue());
	printf("OffsetX  : %d\n", m_camera->OffsetX.GetValue());
	printf("OffsetY  : %d\n", m_camera->OffsetY.GetValue());
	printf("Gain     : %.1f\n", m_camera->Gain.GetValue());

	m_camera->GainAuto.SetValue(GainAuto_Off, false);
	m_camera->Gain.SetValue(parameters.Gain());
	m_camera->ExposureTime.SetValue(parameters.ExposureTime());
	// Camera might be mono or color
	m_camera->PixelFormat.SetValue(PixelFormat_Mono8);

	//if we have a color camera take only blue channel;
	try
	{
		// Set the red balance ratio
		m_camera->BalanceRatioSelector.SetValue(BalanceRatioSelector_Red);
		m_camera->BalanceRatio.SetValue(0.0);
		m_camera->BalanceRatioSelector.SetValue(BalanceRatioSelector_Green);
		m_camera->BalanceRatio.SetValue(0.0);
		m_camera->BalanceRatioSelector.SetValue(BalanceRatioSelector_Blue);
		m_camera->BalanceRatio.SetValue(1.0);
	}
	catch (...)
	{
		printf("WARNING: Can not set Color Balance, monochrome ?\n");
	}

	//check if there is a GPIO for Flash triggring
	if (parameters.UvFlash())
	{
		try
		{
			m_camera->ShutterMode.SetValue(ShutterMode_GlobalResetRelease);
			// if the line is GPIO (maybe our camera, only line 3 and 4 is programable)
			m_camera->LineSelector.SetValue(LineSelector_Line4);   // This value could be LineSelector_Line0 - 7,
			m_camera->LineMode.SetValue(LineMode_Output); // set this line as output
			m_camera->LineSource.SetValue(LineSource_ExposureActive);
			m_camera->LineInverter.SetValue(true); //// Enable the line inverter for the I/O line selected
			//
			bFlashTrigger = true;
		}
		catch (...)
		{
			printf("Uv Flash: Failed to set Camera to GlobalReleaseReset, revert to  Global shutter");
			bFlashTrigger = false;
			m_camera->ShutterMode.SetValue(ShutterMode_Rolling);
		}
	}
	else {
		bFlashTrigger = false;
		m_camera->ShutterMode.SetValue(ShutterMode_Rolling);
	}
	//
	int64_t	imgWidth = parameters.ImgWidth();
	int64_t imgHeight = parameters.ImgHeight();
	int64_t	xOffset = parameters.XOffset();
	int64_t yOffset = parameters.YOffset();
	//
	int64_t	maxWidth = m_camera->SensorWidth.GetValue();
	int64_t maxHeight = m_camera->SensorHeight.GetValue();
	/*
	* if no image Size is given in input maximize image
	*/
	m_camera->CenterX = false;
	m_camera->CenterY = false;
	m_camera->OffsetX = 0;
	m_camera->OffsetY = 0;
	//
	m_camera->ReverseX.SetValue(parameters.ReverseX());
	m_camera->ReverseY.SetValue(parameters.ReverseY());
	//
	m_camera->Width = (imgWidth > 0 && imgWidth < maxWidth - xOffset) ? imgWidth : maxWidth - xOffset;
	m_camera->Height = (imgHeight > 0 && imgHeight < maxHeight - yOffset) ? imgHeight : maxHeight - yOffset;
	//
	m_camera->OffsetX = (xOffset > 0) ? xOffset / 8 * 8 : 0;
	m_camera->OffsetY = (yOffset > 0) ? yOffset / 8 * 8 : 0;
	//
	imageWidth = m_camera->Width();
	imageHeight = m_camera->Height();
	//
	m_image.Create(PixelType_Mono8, (int)m_camera->Width(), (int)m_camera->Height());
	// 
	// 
	//
	printf("Width      : %d \n", m_camera->Width());
	printf("Height     : %d \n", m_camera->Height());
	printf("OffsetX    : %d\n", m_camera->OffsetX());
	printf("OffsetY    : %d\n", m_camera->OffsetY());
	printf("Exposure   : %.1f\n", m_camera->ExposureTime());
	printf("Gain       : %f \n", m_camera->Gain());
	//
	//
	//m_camera->AcquisitionMode.SetValue(AcquisitionMode_SingleFrame); 
	//m_camera->AcquisitionStart.Execute();
	m_camera->GrabOne(5000, m_ptrGrabResult);
	//m_camera->StartGrabbing(1);
	//start acquisition thread	
	//m_camera->RetrieveResult(5000, m_ptrGrabResult, TimeoutHandling_Return);
	m_image.AttachGrabResultBuffer(m_ptrGrabResult);
	if (cameraClock == 0) cameraClock = parameters.CameraClock();
	timestamp = (double)m_ptrGrabResult->GetTimeStamp() / (double)cameraClock;
	//vTimer2 = vTimer2_TICK;	//
	// Determine the sensor readout time under the current settings
	double d = m_camera->SensorReadoutTime.GetValue();

	printf("SensorReadoutTime : %f \n", m_camera->SensorReadoutTime.GetValue());
	printf("ReverseX          : %d \n", m_camera->ReverseX.GetValue());
	printf("ReverseY          : %d \n", m_camera->ReverseY.GetValue());

	printf("MaxNumBuffer      : %d\n", m_camera->MaxNumBuffer.GetValue());
	printf("MaxNumGrabResults : %d\n", m_camera->MaxNumGrabResults.GetValue());
	//
	m_image.Release();
	// this is to release the previus one after all parameter is set, AAA
	m_ptrGrabResult.Release();
	m_camera->Close();
	bReturn = true;
	return bReturn;
}

// ---------------------------------------------------------------------------
// Creates the 48 plot windows (8 rows x 6 columns) and configures their series.
// The windows are repositioned by OnSize() when the frame is resized.
// ---------------------------------------------------------------------------
bool CMainFrame::InitPlots()
{
	CRect Rect0;
	GetClientRect(Rect0);
	
	int winId0 = 12000;
	CRect plot_Rect, stats_Rect;

	int iWidth0 = 1; //space from left
	int iWidth1 = (int)((double)(Rect0.Width() - iWidth0) / ((double)nColCount + 1 / 13) / 13);    // space from the right
	int iWidth = (int)(((double)Rect0.Width() - iWidth0 - iWidth1) / nColCount);
	int iHigh0 = 1;  //space from Top
	int ntmSpace = 20; // status bar size
	int iHigh = (int)(((double)Rect0.Height()- ntmSpace - iHigh0) / nRowCount);
	int iLeft, iTop, iRight, iBottom;

	double minX = 0;
	double maxX = 10;

	double minY = 130;
	double maxY = 150;
	nWell = nRowCount*nColCount;
	
	delete[] m_Plot;                 // do not leak a second plot array
	m_Plot = new myPlot[nWell];

	for (int i = 0; i < nWell; i++)
		m_Plot[i].pParent = this;

	CStringA str;

	int iCount = 0;
	for (int iRow = 0; iRow < nRowCount; iRow++) // 8
		for (int iCol = 0; iCol < nColCount; iCol++) //6			
		{
			// set rectangle from left, top, right, and bottom
			iLeft   = iCol* (iWidth + 0) + iWidth0;
			iTop    = iRow* (iHigh + 0)  + iHigh0;
			iRight  = iLeft + iWidth;     // (iCol + 1)*(iWidth + 0) + iWidth0 - 0;
			iBottom = iTop + iHigh;       // (iRow + 1)*(iHigh + 0) + iHigh0 - 0;
			//
			plot_Rect.SetRect(iLeft, iTop, iRight, iBottom);
			//
			m_Plot[iCount].Create(WS_CHILD | WS_VISIBLE, plot_Rect, this, winId0);
			// Set Series
			//Series 0 = Raw Trace
			m_Plot[iCount].SetSerie(0, PS_SOLID, RGB(127, 127, 127), 0.0, 300.0, "Pe");
			//Series 1 = Peaks
			m_Plot[iCount].SetSerie(1, PS_SOLID, RGB(255,   0,   0), 0.0, 300.0, "Pe");
			// Series 2 = runThresh
			m_Plot[iCount].SetSerie(2, PS_SOLID, RGB(  0, 255, 255), 0.0, 300.0, "Pe");
			// Series 3 = lowPass
			m_Plot[iCount].SetSerie(3, PS_SOLID, RGB(  0,   0,   0), 0.0, 300.0, "Pe");
			// Series 4 = runMin
			m_Plot[iCount].SetSerie(4, PS_SOLID, RGB(  0,   0, 255), 0.0, 300.0, "Pe");
			// Series 5 = runMax
			m_Plot[iCount].SetSerie(5, PS_SOLID, RGB(  0,   0, 255), 0.0, 300.0, "Pe");

			m_Plot[iCount].m_bAutoScrollX = TRUE;
			m_Plot[iCount].m_bctlBorder = false;		// control border
			m_Plot[iCount].m_bplotBorder = false;		// plot border
			m_Plot[iCount].m_blegendBorder = false;	// legend border
			
			m_Plot[iCount].m_bPrimaryLegend = false;	// primary legend
			//m_Plot[iCount].SetLegend(0, 1, 0x00 , "TTT");	// primary legend

			m_Plot[iCount].m_bSecondaryLegend = false;	// secondary legend
			
			//str.Format("%c%d", iRow + 'A', iCol+1);
			m_Plot[iCount].m_TextScale = 5.0;
			m_Plot[iCount].m_bStats = true;	            // do print Stats
			//m_Plot[iCount].SetStats(0, (CStringA) sWell.GetAt(iCount+1), "",  0.0);	          // sWell label
			m_Plot[iCount].SetStats(1, "RR",  " = %.1f s",  1.0);	  // RR Distance in sec
			m_Plot[iCount].SetStats(2, "FOC", " = %.1f %%", 1.0);  // Contraction in %
			m_Plot[iCount].SetStats(3, "Base"," = %.1f mm", 3.9); // Base distance in mm
			m_Plot[iCount].SetStats(4, "SNR", " = %.1f dB", 0.0); // Noise in %

			m_Plot[iCount].m_bAxisLY = TRUE;			// left axis
			m_Plot[iCount].m_bAxisRY = false;			// right axis
			m_Plot[iCount].m_bAxisBX = TRUE;			// bottom axis		
			m_Plot[iCount].m_bDrawGrid = false;			// bottom axis		
			//m_Plot[iCount].m_timeaxis.m_maxtime = 60;               // at 50fps 3000frames=60sec
			//SetBXRange(CTime((double)0), CTime((double)100)); 
			m_Plot[iCount].SetBXRange(minX, maxX, TRUE);
			m_Plot[iCount].SetLYRange(minY, maxY);
			//
			//
			iCount++;
		}
	canSize = FALSE;
	return true;
}

// ---------------------------------------------------------------------------
// Clears the time base and all traces (start of a measurement).
// ---------------------------------------------------------------------------
bool CMainFrame::resetBuffer()
{
	m_time.reset();
	for (int i = 0; i < nWell; i++)
	{
		m_trace[i].reset();
		m_trace[i].initialize();
	}
	return true;
}

// ---------------------------------------------------------------------------
// Allocates the 48 traces and sizes their ring buffers from the frame rate:
//   fastTrace 0.33 s   slowTrace 10 s   rawTrace 1 h   lowPass 3 samples
// Must be called after InitCamera() (the buffer sizes depend on the real fps).
// ---------------------------------------------------------------------------
bool CMainFrame::InitBuffer()
{
	//double fps = m_camera->AcquisitionFrameRate.GetValue();
	double fps = parameters.FrameRate();
	
	delete[] m_trace;                // do not leak a second trace array
	m_trace = new trace[nWell];
	//printf("InitBuffer: FPS %.1f fastTrace %.1f slowTrace %.1f allTrace %.1f\n", fps, fastTrace*fps, slowTrace*fps, allTrace*fps);
	//
	m_time.resize((int)(allTrace * fps));
	//
	for (int i = 0; i < nWell; i++) {
		m_trace[i].resize((int)(fastTrace * fps), (int)(slowTrace * fps), (int)(allTrace * fps), lowPass, nPeak);  //Takes normalized pixSum
		m_trace[i].slowTrace.num = i;
		m_trace[i].noiseThresh = parameters.NoiseThresh();
		m_trace[i].peakThresh  = parameters.PeakThresh();
		pPixThreshL[i] = pixThresh;
		pPixThreshR[i] = pixThresh;

	}

	//
	return true;
}

//#define USING_ADD_DATA_UPDATE

//#ifdef USING_ADD_DATA_UPDATE
//int gl_Update = 0;
//int gl_UpdateSave = 20;
//#endif

extern CDemoApp theApp;

VOID CALLBACK myStartMeasurement(HWND hwnd, UINT message, unsigned long long idTimer, DWORD dwTime)
{
	theApp.pMainFrame->StartMeasurement();
}

VOID CALLBACK myStopMeasurement(HWND hwnd, UINT message, unsigned long long idTimer, DWORD dwTime)
{
	theApp.pMainFrame->StopMeasurement();
}

VOID CALLBACK myUpdateScreen(HWND hwnd, UINT message, unsigned long long idTimer, DWORD dwTime)
{
	theApp.pMainFrame->updateScreen();
}

// ---------------------------------------------------------------------------
// Screen refresh (2 Hz): redraw the plots during a measurement or the ROI
// preview between measurements, update the live statistics and the title bar.
// ---------------------------------------------------------------------------
void CMainFrame::updateScreen()
{
	currTime = myNowSec();
	CString str;
	//
	if (bMeasuring && !bDrawROIs)
	{
		drawPlots();
		double dDur = currTime - measurementStartTime;
		double fps = (dDur > 0.001) ? m_time.NELE() / dDur : 0.0;
		str.Format(L"FOC48: Measurement %d/%d for %8.1f sec of %8.1f sec. Frame %d fps %.1f timeouts %d bDrawRoi %d",
			iMeasurement, nMeasurement, dDur, measurementDuration, m_time.NELE(), fps, nFrameTimeouts, bDrawROIs);
	} else if (bGrabbing && bDrawROIs){
		drawROIs();
	    str.Format(L"Next Measurement %d/%d of %8.1f starts in %8.1f sec", iMeasurement, nMeasurement, measurementDuration, measurementStartTime - currTime);
	} else {
		str.Format(L"FOC48: Next Measurement %d/%d of %8.1f starts in %8.1f sec", iMeasurement, nMeasurement, measurementDuration, measurementStartTime- currTime);
		
	}
	/*
	CString strPercentDone;	
	strPercentDone.Format(L"%.1f", (currTime - measurementStartTime)/saveTime);
	m_wndStatusBar.SetPaneText(m_wndStatusBar.CommandToIndex(ID_SEPARATOR), strPercentDone);
	m_wndStatusBar.UpdateWindow();
	*/
	SetWindowText(str);
}

// ---------------------------------------------------------------------------
// Copies the parameters from the XML file into the frame (buffer sizes, timers,
// thresholds, save options) and applies the saved menu state.
// ---------------------------------------------------------------------------
void CMainFrame::importParameters()
{
	bSimulate           = parameters.Simulate();
	bAutoSave           = parameters.AutoSave();
	//
	bUvFlash            = parameters.UvFlash();
	bStimulate          = parameters.Stimulate();
	rrVal               = parameters.RR();

	bExternalTrigger    = parameters.ExternalTrigger();

	measurementDuration = parameters.Duration();
	measurementInterval = parameters.Interval() * 60 * 60;   //convert from h to sec
	nMeasurement        = parameters.Measurements();	
	pixThresh           = parameters.PixThresh();
	saveTime            = parameters.SaveTime();
	pixUse              = parameters.PixUse();
	bReverseX           = parameters.ReverseX();
	bReverseY           = parameters.ReverseY();
	suffix				= parameters.Suffix();
	pixel_per_mm        = parameters.Pixel_per_mm();
	//
	expName             = parameters.ExpName();

	stimulationBoard.setPort(parameters.ArduinoCOM());

	bColorByTwitch   = parameters.ColorByTwitch();
	bColorByBase     = parameters.ColorByBase();

	myPreSetMenu(parameters.get_mySet_mskEHM());

}

int nFF = 0;
int nSS = 0;
// delta time in ms since the previous call (monotonic 64 bit clock)
long long __fastcall myTimePass_ms(long long &llLast)
{
	using namespace std::chrono;
	long long now = (long long)duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
	long long dn = (llLast == 0) ? 0 : (now - llLast);
	llLast = now;
	return dn;
}

// ---------------------------------------------------------------------------
// Frame polling, called by the checkFrameTimer (every checkFrameInterval ms).
// Retrieves at most one frame, runs the analysis and updates two status panes
// (frame interval in ms, frame counter with '*' when no frame was available).
//
// Note: this runs on the UI thread, so a slow analysis delays repainting.  A
// 1 s timeout (instead of 5 s) and the exception guard keep the window alive
// when the camera stalls.
// ---------------------------------------------------------------------------
VOID CALLBACK myCheckFrame(HWND hwnd, UINT message, UINT_PTR idTimer, DWORD dwTime)
{
	CMainFrame *pMain = dynamic_cast<CMainFrame *>(theApp.m_pMainWnd); if (pMain == NULL)return;	
	if (!pMain->bGrabbing || pMain->m_camera == NULL) return;

	static long long llLast = 0;
	long long dn = myTimePass_ms(llLast);	// ms since the previous frame
	int nFF_Count = 0;

	// A timeout or an exception must not leave this loop; the old code blocked
	// the UI thread for up to 5 s inside RetrieveResult().
	try {
		if (pMain->m_camera->RetrieveResult(1000, pMain->m_ptrGrabResult, TimeoutHandling_Return)) {
			if (pMain->m_ptrGrabResult.IsValid() && pMain->m_ptrGrabResult->GrabSucceeded()) {
				pMain->addFrameBuffer(pMain->m_ptrGrabResult);
				pMain->analyzeFrame();
				nFF_Count++;
			}
			else {
				pMain->nFrameDrops++;
			}
		}
	}
	catch (const std::exception &ex) {
		pMain->nFrameTimeouts++;
		printf("RetrieveResult failed: %s\n", ex.what());
	}

	// information
	wchar_t wStr[16];
	swprintf_s(wStr, 14, L"%d", (int)dn); pMain->myShowInStatusBar(wStr, 3); nFF += nFF_Count;
	swprintf_s(wStr, 14, L"%d%c", nFF, (nFF_Count > 0) ? ' ' : '*');	pMain->myShowInStatusBar(wStr, 2);
}


// ---------------------------------------------------------------------------
// Makes the current frame available to the display/saving (m_image) and keeps a
// ring of the last imageStackSize grab results for the AVI export.
// Called once per frame from myCheckFrame(), before analyzeFrame().
// ---------------------------------------------------------------------------
bool CMainFrame::addFrameBuffer(Pylon::CGrabResultPtr& m_result_ptr)
{	
	m_image.AttachGrabResultBuffer(m_result_ptr);
	myNewMethodPreCheck();

	// imageStackSize comes from the parameter file - never divide by zero
	if (imageStackSize < 1 || imageStackSize > 5000) imageStackSize = 1;

	imageStackIndx = imageStackNum % imageStackSize;
	imageStackNum++;
	int nNext = imageStackNum % imageStackSize;

	if (imageStackNum >= imageStackSize)
		m_imageStack[nNext].Release();
	
	m_imageStack[imageStackIndx] = m_result_ptr;

	return true;
}


void __fastcall CMainFrame::myNewMethodPreCheck(void)
{
	if ((mskEHM & MY_CAL_MASK) != 0)
	{
		myCal_1(); mskEHM &= ~MY_CAL_MASK;
	}
	else if ((mskEHM & MY_NEW_METHOD_MASK) != 0 && (!eFit->isINIT_OK()))   // user select the new methods, but we never started
	{
		myCal_1(); mskEHM &= ~MY_CAL_MASK;
		if (!eFit->isINIT_OK()){			// we try to start, but still not start, we toggle back
			myNewMethodToggle();
		}
	}
}
void CMainFrame::analyzeFrameSimulate() 
{
	iFrame++;
	timestamp = (double) clock(); //time in seconds
	//
	m_time.put(timestamp);
	//
	simulateDistance();
	//calcDistance();
	findPeaks();
	AddData();
	Sleep(5);
}

// ---------------------------------------------------------------------------
// Analysis of one frame: time stamp -> distances -> ring buffers -> peaks.
// Called from myCheckFrame() with the frame already attached to m_image.
// ---------------------------------------------------------------------------
void CMainFrame::analyzeFrame()
{
	iFrame++;
	//m_image.AttachGrabResultBuffer(m_ptrGrabResult);
	timestamp = (double) m_ptrGrabResult->GetTimeStamp() / (double) cameraClock;
	//
	m_time.put(timestamp);
	//
	calcDistanceP();
	//calcDistance();
	findPeaks();
	AddData();
	//
	// keep image in circ_buffer
	//

	// following code has beed in addFrameBuffer()
	//imageStackNum++;
	//imageStackIndx = (imageStackIndx + 1 == imageStackSize) ? 0 : imageStackIndx + 1;
	////	
	//m_imageStack[imageStackIndx]=m_ptrGrabResult;	
}

// ---------------------------------------------------------------------------
// Pushes the newest values of the six plot series of every well
//   series 0 raw distance, 1 peaks, 2 cut-off, 3 low pass, 4 slow max, 5 slow min
// ---------------------------------------------------------------------------
void CMainFrame::AddData()
{
	static BOOL pros = { FALSE };
	if (! pros){
		pros = TRUE;
		// fastTrace conains filtered Data, with 
		// m_Plot[i].AddPoint(0, timestamp, *m_trace[i].fastTrace.getPtr());			
		for (int i = 0; i < nWell; i++) {
			m_Plot[i].AddPoint(0, timestamp, *m_trace[i].rawTrace.getPtr()); 
			//m_Plot[i].AddPoint(2, timestamp, *m_trace[i].slowTrace.getPtr());
			m_Plot[i].AddPoint(2, timestamp, *m_trace[i].getCutOffPtr());
			m_Plot[i].AddPoint(3, *m_trace[i].lowPass.centerTimePtr(), *m_trace[i].lowPass.centerPtr());
			m_Plot[i].AddPoint(4, timestamp, *m_trace[i].slowTrace.maxPtr());
			m_Plot[i].AddPoint(5, timestamp, *m_trace[i].slowTrace.minPtr());
		}
		
		//printf("max %8.3f trace %8.3f min %8.3f peakCut %8.3f noiseCut %8.3f cutOff %8.3f\n",
		//	m_trace[10].slowTrace.MAX(), m_trace[10].rawTrace.getLast(), m_trace[10].slowTrace.MIN(),
		//	m_trace[10].peakCut, m_trace[10].noiseCut,  *m_trace[10].getCutOffPtr() );
		//
		pros = FALSE;
	}
}

void CMainFrame::UpdateView()
{
	printf("UpdateView() Frame: %d\n", iFrame);
	//
	static BOOL pros = { FALSE };
	if (!pros){
		pros = TRUE;
		//double dStart = (double)(clock()) / (double)CLOCKS_PER_SEC * 1000;
		//
		for (int i = 0; i < nWell; i++)
		{
			m_Plot[i].Invalidate();
			m_Plot[i].UpdateWindow();
		}
		//double dNow = (double)(clock()) / (double)CLOCKS_PER_SEC * 1000;
		pros = FALSE;
		//printf("Update %d Plots took %G ms\n", nWell, dNow - dStart);
	}
}


#define SC_MAXIMIZE2		0xF032	// when double click on the title bar
#define SC_RESTORE2			0xF122
#define SC_SZLEFT2			0xF001	//Resize from left
#define SC_SZRIGHT2			0xF002 //(SC_SZRIGHT, Resize from right)
#define SC_SZTOP2			0xF003 //(SC_SZTOP, Resize from top)
#define SC_SZTOPLEFT2		0xF004 //(SC_SZTOPLEFT, Lock the bottom right corner of the form, the top left corner move for resize)
#define SC_SZTOPRIGHT2		0xF005 //(SC_SZTOPRIGHT, Same from bottom left corner)
#define SC_SZBOTTOM2		0xF006 //(SC_SZBOTTOM, Lock top right and left border, resize bottom)
#define SC_SZBOTTOMLEFT2	0xF007 //(SC_SZBOTTOMLEFT, Lock top and right border, resize other border)
#define SC_SZBOTTOMRIGHT2	0xF008 //(SC_SZBOTTOMRIGHT, Lock left and top border and resize other)
#define SC_SZDRAG			0xF009 //(SC_SIZE | 0x9, Drag from anywhere)

void CMainFrame::OnSysCommand(UINT nID, LPARAM lParam)
{
	//	
	if (nID <= SC_SZBOTTOMRIGHT2 && nID >= SC_SIZE){
		CRect Rect0;
		GetClientRect(Rect0);
		CMainFrame::OnSize(7, Rect0.Width(), Rect0.Height());
		//CFrameWnd::OnSysCommand(nID, lParam);    // no need this line
	}
	else{
		switch (nID)
		{
		case SC_MAXIMIZE:;
		case SC_MAXIMIZE2:;
			while (1){
				CRect Rect0;
				GetClientRect(Rect0);
				CMainFrame::OnSize(SIZE_MAXIMIZED, Rect0.Width(), Rect0.Height());
				break;
			}
			break;
		case SC_RESTORE:;
		case SC_RESTORE2:;
			while (1){
				CRect Rect0;
				GetClientRect(Rect0);
				CMainFrame::OnSize(SIZE_RESTORED, Rect0.Width(), Rect0.Height());
				break;
			}
			break;
		default:
			CFrameWnd::OnSysCommand(nID, lParam);
#ifdef _DEBUG
			if (nID != SC_CLOSE){
				wchar_t wStr[80];
				swprintf_s(wStr, 80, L"OnSysCommand: nID=0x%08x, lParam=0x%08x", nID, lParam); myShowInStatusBar(wStr);
			}
#endif
		}
	}
}

void CMainFrame::OnSize(UINT nType, int cx, int cy)
{
	//if (nType!=0&&cx!=0&cy!=0)
	CFrameWnd::OnSize(nType, cx, cy);
	if (canSize){	
		canSize = false;
		double topSpace = 1; //space from Top
		double leftSpace = 1; //space from left
		double rightSpace;
		double dWidth;
		double dHeight;
		while (1){
			CRect Rect0;
			GetClientRect(Rect0);
			double btmSpace = 20; // status bar size		
			rightSpace = (double)(Rect0.Width() - leftSpace) / ((double)nColCount + 1 / 13) / 13;    // space from the right
			dWidth = ((double)(Rect0.Width()) - leftSpace - rightSpace) / (double)nColCount;
			dHeight = ((double)(Rect0.Height()) - topSpace - btmSpace) / (double)nRowCount;
			break;
		}
		double dLeft, dTop, dRight, dBtm;
		CRect Rect;
		int iCount = 0;
		for (int iRow = 0; iRow < nRowCount; iRow++) // 8
			for (int iCol = 0; iCol < nColCount; iCol++) //6			
			{
				dLeft  = (double) iCol * dWidth + leftSpace;
				dTop   =  (double) iRow * dHeight + topSpace;
				dRight = dLeft + dWidth;
				dBtm   = dTop + dHeight;

				Rect.SetRect((int)(dLeft + 0.5e-7), (int)(dTop + 0.5e-7), (int)(dRight + 0.5e-7), (int)(dBtm + 0.5e-7));
				//Rect.SetRect(dLeft, dTop, dRight, dBtm);
				m_Plot[iCount].MoveWindow(Rect);
				//m_Plot[iCount].myDraw();
				iCount++;
			}
		canSize = true;
		//this->UpdateWindow();
	}
}

/////////////////////////////////////////////////////////////////////////////
// CMainFrame diagnostics

#ifdef _DEBUG
void CMainFrame::AssertValid() const
{
	CFrameWnd::AssertValid();
}

void CMainFrame::Dump(CDumpContext& dc) const
{
	CFrameWnd::Dump(dc);
}

#endif //_DEBUG

/////////////////////////////////////////////////////////////////////////////
// CMainFrame message handlers
