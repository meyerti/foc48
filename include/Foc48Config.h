#pragma once

#include <afxstr.h>   // CString (MFC StrTrait, same as the other units)

// ---------------------------------------------------------------------------
// Small JSON session configuration stored in %ProgramData%\foc48.json.
//
// It records the parameter file that was used and the last saved session so
// the next start can resume without a command-line argument.  The parser is
// deliberately minimal (flat object, string/number values) so the program
// does not need a third-party JSON library.
// ---------------------------------------------------------------------------
class Foc48Config
{
public:
	int     version = 1;
	CString parameterFile;      // absolute path of the parameter XML
	CString exportPath;         // last save root (default: C:\labhub\FOC48_DATA)
	CString experimentName;     // last -e / Save-dialog experiment
	CString measurementName;    // last generated measurement name
	CString lastCsv;            // last written .csv
	CString lastSaved;          // date + time of the last save
	CString cameraSerial;       // camera used for the last measurement

	// %ProgramData%\foc48.json (falls back to C:\ProgramData\foc48.json).
	static CString defaultPath();

	// Read/write the flat JSON object.  load() returns false for a missing,
	// unreadable or non-object file; save() writes atomically via a .tmp file.
	bool load(const CString& path);
	bool save(const CString& path) const;
};
