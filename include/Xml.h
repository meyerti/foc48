#pragma once

#ifndef XML_H
#define XML_H

#include <afxcoll.h>  //CStringArray
#include <atlstr.h>   // for CString
#include <stdio.h>
#include <string.h>

// ---------------------------------------------------------------------------
// Minimal XML writer used for the parameter / statistics files.
// Every method is a no-op when the file could not be opened - callers should
// check ok() after construction.
// ---------------------------------------------------------------------------
class Xml {
public:
	CStringArray Element;
	FILE* pFile;

	Xml(CString& fName, const char* mode = "w") {
		pFile = NULL;
		CStringA safName(fName);
		if (fopen_s(&pFile, safName.GetString(), mode) != 0) {
			pFile = NULL;
			return;
		}
		// XML 1.0 is what every reader supports (the old file declared 1.1)
		if (strcmp(mode, "w") == 0) fputs("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n", pFile);
	}

	Xml() { pFile = NULL; }

	~Xml() {
		while (Element.GetCount() > 0) closeElement();
		close();
	}

	bool ok() const { return pFile != NULL; }

	void close() { if (pFile != NULL) fclose(pFile); pFile = NULL; };

	void closeElement() {
		if (!ok()) return;
		int nEle = (int)Element.GetCount();
		if (nEle <= 0) return;
		int nEle1 = nEle - 1;
		CString str = Element.ElementAt(nEle1);
		fprintf(pFile, "</%ls>\n", str.operator LPCWSTR());
		Element.RemoveAt(nEle1);
	}

	void openElement(CString sIn) {
		Element.Add(sIn);
		if (ok()) fprintf(pFile, "<%ls>\n", sIn.operator LPCWSTR());
	}

	void print(CString tag, CString fmt, double val, CString comment)
	{
		if (!ok()) return;
		fmt = L"<" + tag + L">" + fmt + L"</" + tag + L"> <!--" + comment + L"-->\n";
		fprintf(pFile, (LPCSTR)CStringA(fmt), val);
	}

	void print(CString tag, CString fmt, double val)
	{
		if (!ok()) return;
		fmt = L"<" + tag + L">" + fmt + L"</" + tag + L">\n";
		fprintf(pFile, (LPCSTR)CStringA(fmt), val);
	}

	void print(CString tag, CString fmt, CString str)
	{
		if (!ok()) return;
		fmt = L"<" + tag + L">" + fmt + L"</" + tag + L">\n";
		fprintf(pFile, (LPCSTR)CStringA(fmt), str.operator LPCWSTR());
	}
};

#endif
