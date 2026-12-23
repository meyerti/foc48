
#include "48well.h"		// //#include <afxext.h>         // MFC extensions
#include "MainFrm.h"
#include "myHelper.h"	// dirExists
#include "SaveDialogWn.h"
#include "Foc48Config.h"

#include <mmsystem.h>	// timeBeginPeriod
#include <shlwapi.h>	// PathFindExtension, PathFileExists
#pragma comment(lib, "winmm.lib")

#include "myPlot.h"

// Always redirect printf to the file/debug output: a GUI application has no
// console, and the start-up diagnostics are needed in Release too.
#include "DBG_print.h"

using namespace std;


/////////////////////////////////////////////////////////////////////////////
// CDemoApp

BEGIN_MESSAGE_MAP(CDemoApp, CWinApp)
	ON_COMMAND(ID_APP_ABOUT, OnAppAbout)
	ON_COMMAND(ID_FILE_SAVE, OnAppSave)
	ON_COMMAND(ID_START_MEASUREMENT, OnAppStartMeasurement)
	ON_COMMAND(ID_STOP_MEASUREMENT, OnAppStopMeasurement)
	ON_COMMAND(ID_CAMERA_START, OnAppStartCamera)
	ON_COMMAND(ID_CAMERA_STOP, OnAppStopCamera)
	
	//ON_COMMAND(ID_APP_EXIT, OnAppExit)
	//ON_COMMAND(ID_FILE_NEW, CWinApp::OnFileNew)
	//ON_COMMAND(ID_FILE_OPEN, CWinApp::OnFileOpen)
	// Standard print setup command
	//ON_COMMAND(ID_FILE_PRINT_SETUP, CWinApp::OnFilePrintSetup)	
	ON_COMMAND(ID_VIEW_ROIPREVIEW, OnRoiPreview)
	ON_COMMAND(SC_MAXIMIZE, OnMaximize)
	//WM_SYSCOMMAND(SC_MAXIMIZE, OnMaximize);
	//ON_WM_LBUTTONDOWN()
	//ON_WM_RBUTTONDOWN()
	//ON_WM_CLOSE()
	ON_COMMAND(ID_LIGHT_ON,         OnAppUvOn)
	ON_COMMAND(ID_LIGHT_OFF,        OnAppUvOff)
	ON_COMMAND(ID_LIGHT_FLASH,      OnAppUvFlash)
	ON_COMMAND(ID_STIMULATION_X_ON, OnAppXon)
	ON_COMMAND(ID_STIMULATION_X_OFF, OnAppXoff)
	ON_COMMAND(ID_STIMULATION_ON,   OnAppStimOn)
	ON_COMMAND(ID_STIMULATION_PERM, OnAppStimPerm)
	ON_COMMAND(ID_STIMULATION_OFF,  OnAppStimOff)
	ON_COMMAND(ID_TRIGGER_ON,       OnAppTrigOn)
	ON_COMMAND(ID_TRIGGER_OFF,      OnAppTrigOff)
	ON_COMMAND(ID_RR_500,			OnAppRR500)
	ON_COMMAND(ID_RR_32000,         OnAppRR32000)
	ON_COMMAND(ID_STIMULATION_N1,   OnAppN1)
	ON_COMMAND(ID_STIMULATION_N5,   OnAppN5)
	ON_COMMAND(ID_STIMULATION_N160, OnAppN160)
	ON_COMMAND(ID_STIMULATION_W1,   OnAppW1)
	ON_COMMAND(ID_RE_CAL,			OnReCal)
	ON_COMMAND(ID_VIEW_TAG,			OnViewTag)
	ON_COMMAND(ID_USE_NEW_MED,		OnNewMethod)
	ON_COMMAND(ID_VIEW_POLE,		OnDspPole)
	ON_COMMAND(ID_VIEW_NO_TRAP,		OnMouseTrap)
END_MESSAGE_MAP()



/////////////////////////////////////////////////////////////////////////////
// CDemoApp construction

CDemoApp::CDemoApp()
{
	// TODO: add construction code here,
	// Place all significant initialization in InitInstance
	pMainFrame = NULL;
}



/////////////////////////////////////////////////////////////////////////////
// The one and only CDemoApp object

CDemoApp theApp;

CMyCmdLineInfo::CMyCmdLineInfo()
{
	bExpName  = FALSE;
	sExpName  = "";
	sParmFile = "";
}

CMyCmdLineInfo::~CMyCmdLineInfo()
{

}

//void CMyCmdLineInfo::ParseParam(LPCSTR pszParam, BOOL bFlag, BOOL bLast)
void CMyCmdLineInfo::ParseParam(const TCHAR* pszParam, BOOL bFlag, BOOL bLast)
{
	printf("ParseParam: flag=%d param=[%ls]\n", (int)bFlag, pszParam);
	if (bFlag)
	{
		// MFC passes "e:name" for "-e:name" and "e" for "-e name".
		// Accept both forms (the old code only compared with "e" and then read
		// two characters past the end of the string).
		if (!_tcsnicmp(pszParam, L"e:", 2)) {
			bExpName = TRUE;
			sExpName = (pszParam + 2);
		}
		else if (!_tcsicmp(pszParam, L"e")) {
			bExpName = TRUE;              // name follows as the next parameter
		}
		if (!_tcsnicmp(pszParam, L"c:", 2)) {
			sConfigFile = (pszParam + 2);
		}
		else if (!_tcsnicmp(pszParam, L"config:", 7)) {
			sConfigFile = (pszParam + 7);
		}
		if (!_tcsnicmp(pszParam, L"m:", 2))
			sMeaName = (pszParam + 2);
	}
	else if (bExpName && sExpName.IsEmpty()) {
		sExpName = pszParam;              // "-e name"
	}
	CCommandLineInfo::ParseParam(pszParam, bFlag, bLast);
}


/////////////////////////////////////////////////////////////////////////////
// CDemoApp initialization

void myError(HWND hWnd, const char* lpFunction, int dw);

// ---------------------------------------------------------------------------
// Application start-up, in this order:
//   1. parameter file (command line argument or C:\Labhub\import\myrPlate.xml)
//   2. main frame (LoadFrame) and a test load of my48WellFF_vF.dll
//   3. read the parameters, optional experiment name from the command line
//   4. camera initialisation (pylon) - aborts if no device can be opened
//   5. stimulation board initialisation (Arduino) - aborts if not found
//   6. buffers, 48 plot windows and the ROI grid
//   7. timers (frame polling, 2 Hz screen refresh, measurement schedule) and
//      the first measurement
// ---------------------------------------------------------------------------
BOOL CDemoApp::InitInstance()
{
	CWinApp::InitInstance();

	CMyCmdLineInfo rCmdInfo; //CCommandLineInfo rCmdInfo;

	ParseCommandLine(rCmdInfo);
	
	CString cmdPath = rCmdInfo.sConfigFile;
	if (cmdPath.IsEmpty()) cmdPath = rCmdInfo.m_strFileName;
	const CString defParFile = _T("C:\\labhub\\import\\myrPlate.xml");
	const CString cfgPath = Foc48Config::defaultPath();
	Foc48Config session;
	bool bConfigLoaded = false;
	CString inParFile;
	CString header = "FOC48: Header Line";

	printf("Command line: parameter/config=[%ls], -c config=[%ls], experiment=[%ls], bExpName=%d\n",
		cmdPath.operator LPCWSTR(), rCmdInfo.sConfigFile.operator LPCWSTR(),
		rCmdInfo.sExpName.operator LPCWSTR(), (int)rCmdInfo.bExpName);

	if (!cmdPath.IsEmpty())
	{
		// 1) explicit path on the command line: XML parameter file or JSON config
		CString ext = PathFindExtension(cmdPath);
		if (_tcsicmp(ext, L".json") == 0)
		{
			if (!session.load(cmdPath))
			{
				CString msg;
				msg.Format(L"Config file could not be read:\n%ls", cmdPath.operator LPCWSTR());
				MessageBox(NULL, msg, L"FOC48 configuration", MB_OK | MB_ICONERROR);
				return FALSE;
			}
			bConfigLoaded = true;
			inParFile = session.parameterFile;
		}
		else
		{
			inParFile = cmdPath;
		}
	}
	else
	{
		// 2) %ProgramData%\foc48.json
		if (PathFileExists(cfgPath) && session.load(cfgPath) &&
			!session.parameterFile.IsEmpty() && PathFileExists(session.parameterFile))
		{
			bConfigLoaded = true;
			inParFile = session.parameterFile;
		}
		// 3) the lab default parameter file
		else if (PathFileExists(defParFile))
		{
			inParFile = defParFile;
		}
		else
		{
			CString msg;
			msg.Format(L"No parameter file found.\n\nSearched:\n1) command line: (not given)\n2) %ls\n3) %ls",
				cfgPath.operator LPCWSTR(), defParFile.operator LPCWSTR());
			MessageBox(NULL, msg, L"FOC48 configuration", MB_OK | MB_ICONERROR);
			return FALSE;
		}
	}

	if (inParFile.IsEmpty())
	{
		MessageBox(NULL, L"The selected config file does not contain a \"parameterFile\" entry.",
			L"FOC48 configuration", MB_OK | MB_ICONERROR);
		return FALSE;
	}
	if (!PathFileExists(inParFile))
	{
		CString msg;
		msg.Format(L"Parameter file does not exist:\n%ls", inParFile.operator LPCWSTR());
		MessageBox(NULL, msg, L"FOC48 configuration", MB_OK | MB_ICONERROR);
		return FALSE;
	}

	// Store the absolute path so the JSON session config stays valid if the
	// working directory changes.
	wchar_t fullPar[MAX_PATH] = { 0 };
	if (GetFullPathNameW(inParFile, MAX_PATH, fullPar, NULL) > 0)
		inParFile = fullPar;

	printf("Selected parameter file: %ls (config=%ls, json=%d)\n",
		inParFile.operator LPCWSTR(), cfgPath.operator LPCWSTR(), (int)bConfigLoaded);

	// Load standard INI file options (including MRU)
	LoadStdProfileSettings();  

	// create main Frame window
	//
	pMainFrame = new CMainFrame(this);
	
	// ugly way to import the second commandline Argument	
	if (!pMainFrame->LoadFrame(IDR_MAINFRAME) || !pMainFrame->myDllTestLoad())
	{
		MessageBox(NULL, inParFile, L"Failed to load LoadFrame or my48WellFF_vF.dll", 1);
		delete pMainFrame;
		return FALSE;
	}

	// keep this line
	m_pMainWnd = pMainFrame;	// after this line, we do not need delete pMainFrame;

	pMainFrame->ShowWindow(SW_SHOWMAXIMIZED);	
	//pMainFrame->FindStimulationBoard();
	// The main window has been initialized, so show and update it.	
	pMainFrame->UpdateWindow();
	
	//  Only after show, title can be seen
	CControlBar* m_cbar = pMainFrame->GetControlBar(0);

	header.Format(L"FOC48: Import Parameters from %ls", inParFile);
	pMainFrame->SetWindowText(header);
	//pMainFrame->myShowInStatusBar(header);

	Parameters * parameters = &pMainFrame->parameters;

	if ( ! pMainFrame->parameters.read(inParFile)) {
		//
		//MessageBox(NULL, L"Failed to load Parameter File, continue with defaults", inParFile, MB_OK | MB_ICONWARNING);
		MessageBox(NULL, inParFile, L"Parameter File could not be read", 1);
		//exit(1);
		//delete(this);
		return FALSE;
	}
	
	// Apply the last session's save root if the parameter file did not set one.
	if (bConfigLoaded && !session.exportPath.IsEmpty() && !parameters->ExportPathSet())
		parameters->ExportPath(session.exportPath);

	if (rCmdInfo.bExpName) {
		pMainFrame->parameters.ExpName(rCmdInfo.sExpName);
		pMainFrame->expName=rCmdInfo.sExpName;
		pMainFrame->filePath = pMainFrame->parameters.FilePath();
		pMainFrame->bFilePathSet = true;
		if (! dirExists(pMainFrame->filePath) && ! CreateDirectory(pMainFrame->filePath, NULL))
		{
				MessageBox(NULL, pMainFrame->filePath, L"Failed to create",1);
				return FALSE;
		}
	}
	
	else if (bConfigLoaded && !session.experimentName.IsEmpty()) {
		// Resume the last experiment so an unattended start does not wait in
		// the Save Path dialog.
		pMainFrame->parameters.ExpName(session.experimentName);
		pMainFrame->expName = session.experimentName;
		pMainFrame->filePath = pMainFrame->parameters.FilePath();
		pMainFrame->bFilePathSet = true;
		if (!dirExists(pMainFrame->filePath) && !CreateDirectory(pMainFrame->filePath, NULL))
		{
			MessageBox(NULL, pMainFrame->filePath, L"Failed to create", 1);
			return FALSE;
		}
	}
	pMainFrame->parameterFile = inParFile;

	pMainFrame->importParameters();

	// Create the session config on first start, before the first save.
	if (!PathFileExists(cfgPath)) {
		Foc48Config initial;
		initial.parameterFile = inParFile;
		initial.exportPath = parameters->ExportPath();
		initial.experimentName = pMainFrame->expName;
		initial.lastSaved = myDateStamp() + L" " + myTimeStamp();
		if (!initial.save(cfgPath))
			printf("Could not create config %ls\n", cfgPath.operator LPCWSTR());
	}
		
	//
	//connect to camera	
	//
	pMainFrame->SetWindowText(L"Initialize Camera");

	// a 1 ms timer resolution is required by the frame polling timer
	timeBeginPeriod(1);

	bool bCamOK = false;
	try {
		bCamOK = pMainFrame->InitCamera();
	}
	catch (const std::exception &ex) {
		char buf[512];
		sprintf_s(buf, 511, "Camera initialisation failed: %s", ex.what());
		MessageBoxA(NULL, buf, "Camera Init. failed", MB_OK | MB_ICONERROR);
	}
	if (!bCamOK) {
		// without a camera there is nothing to measure
		pMainFrame->OnClose();
		timeEndPeriod(1);
		return FALSE;
	}

	//
	// NOTE: the MySQL initialisation was removed.  A separate lightweight parser
	// now reads the .csv files and pushes them into the results database.
	//
	// initialize Stimulation board.
    // Important: the Camera should be running so we can check the UV Illumination
	//
	pMainFrame->SetWindowText(L"Initialize Stimulation Board");
	
	if (! pMainFrame->InitStimulationBoard()) {
		// Only abort when the run actually needs the board.  With
		// bStimulate = 0 the camera-only acquisition is still valid.
		if (parameters->Stimulate()) {
			MessageBox(0, L"Failed to Initialize Stimulation Board", L"Abort Execution", MB_OK | MB_ICONERROR);
			pMainFrame->OnClose();
			timeEndPeriod(1);
			return FALSE;
		}
		printf("Continuing without stimulation board (bStimulate = 0)\n");
	}

	if (parameters->UvFlash()) {
		printf("Set Flash Time to Exposure Time\n");


	}


	pMainFrame->SetWindowText(L"Initialize Buffer and Plots");
	pMainFrame->InitBuffer();   //initialize Buffer after Camera since buffer size depends on fps
	printf("Init Plots\n"); 
	pMainFrame->InitPlots();
	printf("Init ROIs\n");
	pMainFrame->InitROIs();
	//
	if (pMainFrame->bAutoSave && ! pMainFrame->bFilePathSet)
		pMainFrame->SetSavePath();
		
	//printf("Set Timer\n"); 
	//pMainFrame->bMeasuring = true;

	pMainFrame->mySetTimer();
	//
	pMainFrame->SetWindowText(L"Start Measurement");
	pMainFrame->StartMeasurement();
	//
	pMainFrame->canSize = TRUE;

	return TRUE;
}

class CAboutDlg : public CDialog
{
public:
	CAboutDlg();

// Dialog Data
	//{{AFX_DATA(CAboutDlg)
	enum { IDD = IDD_ABOUTBOX };
	//}}AFX_DATA

	// ClassWizard generated virtual function overrides
	//{{AFX_VIRTUAL(CAboutDlg)
	protected:
	virtual void DoDataExchange(CDataExchange* pDX);    // DDX/DDV support
	//}}AFX_VIRTUAL

// Implementation
protected:
	//{{AFX_MSG(CAboutDlg)
		// No message handlers
	//}}AFX_MSG
	DECLARE_MESSAGE_MAP()
};

CAboutDlg::CAboutDlg() : CDialog(CAboutDlg::IDD)
{
	//{{AFX_DATA_INIT(CAboutDlg)
	//}}AFX_DATA_INIT
}

void CAboutDlg::DoDataExchange(CDataExchange* pDX)
{
	CDialog::DoDataExchange(pDX);	
}

BEGIN_MESSAGE_MAP(CAboutDlg, CDialog)

END_MESSAGE_MAP()

// App command to run the dialog
void CDemoApp::OnAppAbout()
{
	CAboutDlg aboutDlg;
	aboutDlg.DoModal();
}
void CDemoApp::OnAppSave()
{ 
	pMainFrame->Save(TRUE);
	//
	
}

void CDemoApp::OnAppUvOn()
{
	pMainFrame->StimulationBoard_WR("U");
}


void CDemoApp::OnAppUvOff()
{
	//pMainFrame->stimulationBoard.setUV(FALSE);
	pMainFrame->StimulationBoard_WR("u");
	
}

void CDemoApp::OnAppXoff()
{
	//pMainFrame->stimulationBoard.setUV(FALSE);
	pMainFrame->stimulationBoard.write("x\0", 2);
}

void CDemoApp::OnAppXon()
{
	//pMainFrame->stimulationBoard.setUV(FALSE);
	pMainFrame->stimulationBoard.write("X\0", 2);
}


void CDemoApp::OnAppUvFlash()
{
	//pMainFrame->stimulationBoard.setUV(TRUE, TRUE);
	pMainFrame->stimulationBoard.write("F\0", 2);
}

void CDemoApp::OnAppStimOn()
{
	pMainFrame->stimulationBoard.write("S\0", 2);
	//CWnd* wnd = GetMessageBar();//get pointer to status bar
	//wnd - &gt;
	//SetWindowText("Running...");
}

void CDemoApp::OnAppStimOff()
{
	pMainFrame->stimulationBoard.write("s\0", 2);
}

void CDemoApp::OnAppStimPerm()
{
	pMainFrame->stimulationBoard.write("P\0", 2);
}

void CDemoApp::OnAppTrigOn()
{
	//pMainFrame->stimulationBoard.setTrigger(TRUE, FALSE);
	pMainFrame->stimulationBoard.write("T\0", 2);
}

void CDemoApp::OnAppTrigOff()
{
	//pMainFrame->stimulationBoard.setTrigger(FALSE, FALSE);
	pMainFrame->stimulationBoard.write("t\0", 2);
}

void CDemoApp::OnAppRR500()
{
	//pMainFrame->stimulationBoard.setTrigger(FALSE, FALSE);
	pMainFrame->stimulationBoard.set("r" , 500);
}

void CDemoApp::OnAppRR32000()
{
	//pMainFrame->stimulationBoard.setTrigger(FALSE, FALSE);
	pMainFrame->stimulationBoard.set("r", 32000);
}


void CDemoApp::OnAppN1()
{
	//pMainFrame->stimulationBoard.setTrigger(FALSE, FALSE);
	pMainFrame->stimulationBoard.set("N", 1);
}

void CDemoApp::OnAppN5()
{
	//pMainFrame->stimulationBoard.setTrigger(FALSE, FALSE);
	pMainFrame->stimulationBoard.set("N", 5);
}

void CDemoApp::OnAppN160()
{
	//pMainFrame->stimulationBoard.setTrigger(FALSE, FALSE);
	pMainFrame->stimulationBoard.set("N", 160);
}

void CDemoApp::OnAppW1()
{
	//pMainFrame->stimulationBoard.setTrigger(FALSE, FALSE);
	pMainFrame->stimulationBoard.set("W", 1);
}

void CDemoApp::OnAppW2()
{
	//pMainFrame->stimulationBoard.setTrigger(FALSE, FALSE);
	pMainFrame->stimulationBoard.set("W", 2);
}

void CDemoApp::OnAppW5()
{
	//pMainFrame->stimulationBoard.setTrigger(FALSE, FALSE);
	pMainFrame->stimulationBoard.set("W", 5);
}



void CDemoApp::OnAppSendUSB(const char* sCmd)
{
    pMainFrame->stimulationBoard.write(sCmd);
}




void CDemoApp::OnAppStartMeasurement()
{
	pMainFrame->StartMeasurement();
}

void CDemoApp::OnAppStopMeasurement()
{
	pMainFrame->StopMeasurement();
}

void CDemoApp::OnAppStartCamera()
{
	pMainFrame->StartCamera();
}

void CDemoApp::OnAppStopCamera()
{
	pMainFrame->StopCamera();
}


void CDemoApp::OnMaximize()
{	
	pMainFrame->ShowWindow(SW_SHOWMAXIMIZED);
	CRect Rect0;
	pMainFrame->GetClientRect(Rect0);	
	//pMainFrame->canSize = true;
	pMainFrame->OnSize(SIZE_MAXIMIZED, Rect0.Width() - 1, Rect0.Height() - 1);	
	//PostMessage(pMainFrame->m_hWnd, WM_SIZE,)
}

void CDemoApp::OnRoiPreview()
{
	pMainFrame->bDrawROIs = pMainFrame->bDrawROIs ? FALSE :TRUE;
	int myShow = pMainFrame->bDrawROIs ? SW_HIDE : SW_SHOW;
	for (int i = 0; i < pMainFrame->nWell; i++)		pMainFrame->m_Plot[i].ShowWindow(myShow);	
	//
	if (pMainFrame != NULL){
		if (pMainFrame->bDrawROIs){
			if (pMainFrame->h_RoiPreview == NULL){
				pMainFrame->h_RoiPreview = new CPylonImageWindow();
				pMainFrame->h_RoiPreview->Create(1);
				pMainFrame->h_RoiPreview->Show();
			}			
		}
		else{
			if (pMainFrame->h_RoiPreview != NULL){
				pMainFrame->h_RoiPreview->Close();
				delete pMainFrame->h_RoiPreview;
			}
			pMainFrame->h_RoiPreview = NULL;
		}
	}
	
}

void CDemoApp::OnAppNew()
{
	CWinApp::OnFileNew();
}

void CDemoApp::OnReCal()
{
	CMainFrame *pMain = dynamic_cast<CMainFrame *>(theApp.m_pMainWnd);
	if (pMain != NULL)
	{
		pMain->myCal_0();
	}
}
void CDemoApp::OnViewTag()
{
	CMainFrame *pMain = dynamic_cast<CMainFrame *>(theApp.m_pMainWnd);
	if (pMain != NULL)
	{
		pMain->myViewTagToggle();
	}
}
void CDemoApp::OnNewMethod()
{
	CMainFrame *pMain = dynamic_cast<CMainFrame *>(theApp.m_pMainWnd);
	if (pMain != NULL)
	{
		pMain->myNewMethodToggle();
	}
}
void CDemoApp::OnDspPole()
{
	CMainFrame *pMain = dynamic_cast<CMainFrame *>(theApp.m_pMainWnd);
	if (pMain != NULL)
	{
		pMain->myDspPoleToggle();
	}
}
void CDemoApp::OnMouseTrap()
{
	CMainFrame *pMain = dynamic_cast<CMainFrame *>(theApp.m_pMainWnd);
	if (pMain != NULL)
	{
		pMain->myMouseTrapToggle();
	}
}
/////////////////////////////////////////////////////////////////////////////
// CDemoApp commands
