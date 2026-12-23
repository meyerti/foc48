#include <afxwin.h>      // CString must use the MFC StrTrait (same as the other units)
#include "Foc48Config.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string>

namespace
{
	std::string toUtf8(const CString& s)
	{
		if (s.IsEmpty()) return std::string();
		int n = WideCharToMultiByte(CP_UTF8, 0, s, s.GetLength(), NULL, 0, NULL, NULL);
		if (n <= 0) return std::string();
		std::string out((size_t)n, '\0');
		WideCharToMultiByte(CP_UTF8, 0, s, s.GetLength(), &out[0], n, NULL, NULL);
		return out;
	}

	CString fromUtf8(const std::string& s)
	{
		if (s.empty()) return CString();
		int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), NULL, 0);
		if (n <= 0) return CString();
		CString out;
		wchar_t* p = out.GetBuffer(n);
		MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), p, n);
		out.ReleaseBuffer(n);
		return out;
	}

	std::string escapeJson(const CString& s)
	{
		const std::string in = toUtf8(s);
		std::string out;
		out.reserve(in.size() + 8);
		for (unsigned char c : in)
		{
			switch (c)
			{
			case '"':  out += "\\\""; break;
			case '\\': out += "\\\\"; break;
			case '\b': out += "\\b";  break;
			case '\f': out += "\\f";  break;
			case '\n': out += "\\n";  break;
			case '\r': out += "\\r";  break;
			case '\t': out += "\\t";  break;
			default:
				if (c < 0x20)
				{
					char buf[8];
					sprintf_s(buf, "\\u%04X", (unsigned)c);
					out += buf;
				}
				else
				{
					out += (char)c;
				}
			}
		}
		return out;
	}

	bool readFile(const CString& path, std::string& out)
	{
		FILE* f = NULL;
		if (_wfopen_s(&f, path, L"rb") != 0 || f == NULL)
			return false;
		if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return false; }
		long len = ftell(f);
		if (len < 0) { fclose(f); return false; }
		rewind(f);
		out.resize((size_t)len);
		size_t got = (len > 0) ? fread(&out[0], 1, (size_t)len, f) : 0;
		fclose(f);
		out.resize(got);
		return true;
	}

	bool writeFile(const CString& path, const std::string& data)
	{
		// Make sure the parent directory exists (ProgramData normally does).
		int slash = path.ReverseFind(L'\\');
		if (slash > 0)
		{
			CString dir = path.Left(slash);
			CreateDirectoryW(dir, NULL);   // ignore "already exists"
		}

		CString tmpPath = path + L".tmp";
		FILE* f = NULL;
		if (_wfopen_s(&f, tmpPath, L"wb") != 0 || f == NULL)
			return false;
		bool ok = (data.empty() || fwrite(data.data(), 1, data.size(), f) == data.size());
		if (fclose(f) != 0) ok = false;
		if (!ok)
		{
			DeleteFileW(tmpPath);
			return false;
		}
		if (!MoveFileExW(tmpPath, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
		{
			DeleteFileW(tmpPath);
			return false;
		}
		return true;
	}

	void appendUtf8(std::string& out, unsigned cp)
	{
		if (cp <= 0x7F) out += (char)cp;
		else if (cp <= 0x7FF)
		{
			out += (char)(0xC0 | (cp >> 6));
			out += (char)(0x80 | (cp & 0x3F));
		}
		else if (cp <= 0xFFFF)
		{
			out += (char)(0xE0 | (cp >> 12));
			out += (char)(0x80 | ((cp >> 6) & 0x3F));
			out += (char)(0x80 | (cp & 0x3F));
		}
		else
		{
			out += (char)(0xF0 | (cp >> 18));
			out += (char)(0x80 | ((cp >> 12) & 0x3F));
			out += (char)(0x80 | ((cp >> 6) & 0x3F));
			out += (char)(0x80 | (cp & 0x3F));
		}
	}

	bool parseString(const std::string& js, size_t& pos, std::string& out)
	{
		if (pos >= js.size() || js[pos] != '"') return false;
		pos++; out.clear();
		while (pos < js.size())
		{
			char c = js[pos++];
			if (c == '"') return true;
			if (c != '\\') { out += c; continue; }
			if (pos >= js.size()) return false;
			char e = js[pos++];
			switch (e)
			{
			case '"': out += '"'; break;
			case '\\': out += '\\'; break;
			case '/': out += '/'; break;
			case 'b': out += '\b'; break;
			case 'f': out += '\f'; break;
			case 'n': out += '\n'; break;
			case 'r': out += '\r'; break;
			case 't': out += '\t'; break;
			case 'u':
			{
				if (pos + 4 > js.size()) return false;
				unsigned cp = (unsigned)strtoul(js.substr(pos, 4).c_str(), NULL, 16);
				pos += 4;
				appendUtf8(out, cp);
				break;
			}
			default: return false;
			}
		}
		return false;
	}

	bool findValue(const std::string& js, const char* key, std::string& value, bool& isString)
	{
		std::string needle = "\"";
		needle += key;
		needle += "\"";
		size_t p = js.find(needle);
		if (p == std::string::npos) return false;
		p = js.find(':', p + needle.size());
		if (p == std::string::npos) return false;
		p++;
		while (p < js.size() && (js[p] == ' ' || js[p] == '\t' || js[p] == '\r' || js[p] == '\n')) p++;
		if (p < js.size() && js[p] == '"')
		{
			isString = true;
			return parseString(js, p, value);
		}
		size_t q = p;
		while (q < js.size() && js[q] != ',' && js[q] != '}' && js[q] != '\r' && js[q] != '\n') q++;
		value = js.substr(p, q - p);
		while (!value.empty() && (value.back() == ' ' || value.back() == '\t')) value.pop_back();
		isString = false;
		return true;
	}
}

CString Foc48Config::defaultPath()
{
	wchar_t buf[MAX_PATH] = { 0 };
	DWORD n = GetEnvironmentVariableW(L"ProgramData", buf, MAX_PATH);
	if (n > 0 && n < MAX_PATH)
		return CString(buf) + L"\\foc48.json";
	return L"C:\\ProgramData\\foc48.json";
}

bool Foc48Config::load(const CString& path)
{
	std::string js;
	if (!readFile(path, js)) return false;
	size_t p = 0;
	while (p < js.size() && (js[p] == ' ' || js[p] == '\t' || js[p] == '\r' || js[p] == '\n')) p++;
	if (p >= js.size() || js[p] != '{') return false;

	std::string v; bool isString = false;
	if (findValue(js, "version", v, isString)) version = atoi(v.c_str());
	auto getStr = [&](const char* key, CString& out) {
		std::string s; bool isS = false;
		if (findValue(js, key, s, isS) && isS) out = fromUtf8(s);
	};
	getStr("parameterFile", parameterFile);
	getStr("exportPath", exportPath);
	getStr("experimentName", experimentName);
	getStr("measurementName", measurementName);
	getStr("lastCsv", lastCsv);
	getStr("lastSaved", lastSaved);
	getStr("cameraSerial", cameraSerial);
	return true;
}

bool Foc48Config::save(const CString& path) const
{
	std::string js = "{\n";
	js += "  \"version\": " + std::to_string(version) + ",\n";
	js += "  \"parameterFile\": \"" + escapeJson(parameterFile) + "\",\n";
	js += "  \"exportPath\": \"" + escapeJson(exportPath) + "\",\n";
	js += "  \"experimentName\": \"" + escapeJson(experimentName) + "\",\n";
	js += "  \"measurementName\": \"" + escapeJson(measurementName) + "\",\n";
	js += "  \"lastCsv\": \"" + escapeJson(lastCsv) + "\",\n";
	js += "  \"lastSaved\": \"" + escapeJson(lastSaved) + "\",\n";
	js += "  \"cameraSerial\": \"" + escapeJson(cameraSerial) + "\"\n";
	js += "}\n";
	return writeFile(path, js);
}

