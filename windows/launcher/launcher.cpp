// ZETAI 剪切板单文件启动器
// 内嵌完整运行包（Qt DLL、插件、主程序），首次运行时解包到
// %LOCALAPPDATA%\ZETAIClipboard\app-<buildId> 并启动主程序。
// 构建方式见 windows/package-single-exe.py。

#include <windows.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace {

const wchar_t kBuildId[] = L"__BUILD_ID__";
const wchar_t kResourceName[] = L"ZETAIBUNDLE";
const wchar_t kInnerExe[] = L"ZETAIClipboard.exe";

std::wstring joinPath(const std::wstring &a, const std::wstring &b) {
	if (a.empty()) return b;
	if (a.back() == L'\\' || a.back() == L'/') return a + b;
	return a + L"\\" + b;
}

bool fileExists(const std::wstring &path) {
	const DWORD attrs = GetFileAttributesW(path.c_str());
	return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

bool dirExists(const std::wstring &path) {
	const DWORD attrs = GetFileAttributesW(path.c_str());
	return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY);
}

bool ensureDir(const std::wstring &path) {
	if (path.empty()) return false;
	if (dirExists(path)) return true;
	const size_t pos = path.find_last_of(L"\\/");
	if (pos != std::wstring::npos && pos > 0) {
		if (!ensureDir(path.substr(0, pos))) return false;
	}
	return CreateDirectoryW(path.c_str(), nullptr) != 0 || GetLastError() == ERROR_ALREADY_EXISTS;
}

bool removeTree(const std::wstring &path) {
	const DWORD attrs = GetFileAttributesW(path.c_str());
	if (attrs == INVALID_FILE_ATTRIBUTES) return true;
	if (!(attrs & FILE_ATTRIBUTE_DIRECTORY)) {
		SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
		return DeleteFileW(path.c_str()) != 0;
	}
	SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
	WIN32_FIND_DATAW fd{};
	const std::wstring pattern = joinPath(path, L"*");
	HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
	if (h != INVALID_HANDLE_VALUE) {
		do {
			if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
			removeTree(joinPath(path, fd.cFileName));
		} while (FindNextFileW(h, &fd));
		FindClose(h);
	}
	return RemoveDirectoryW(path.c_str()) != 0;
}

void showError(const std::wstring &message) {
	MessageBoxW(nullptr, message.c_str(), L"ZETAI 剪切板", MB_ICONERROR | MB_OK);
}

uint32_t readU32(const unsigned char *p) {
	return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
	       (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

uint64_t readU64(const unsigned char *p) {
	return static_cast<uint64_t>(readU32(p)) | (static_cast<uint64_t>(readU32(p + 4)) << 32);
}

std::wstring utf8ToWide(const unsigned char *data, size_t len) {
	if (len == 0) return std::wstring();
	int need = MultiByteToWideChar(CP_UTF8, 0, reinterpret_cast<const char *>(data), static_cast<int>(len), nullptr, 0);
	if (need <= 0) return std::wstring();
	std::wstring out(static_cast<size_t>(need), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, reinterpret_cast<const char *>(data), static_cast<int>(len), &out[0], need);
	return out;
}

// 解析内嵌包并写入目标目录，成功返回 true。
bool extractBundle(const unsigned char *data, size_t size, const std::wstring &targetDir) {
	static const char kMagic[8] = {'Z', 'T', 'A', 'P', '1', 0, 0, 0};
	if (size < 12 || memcmp(data, kMagic, 8) != 0) return false;
	const uint32_t count = readU32(data + 8);
	size_t offset = 12;
	for (uint32_t i = 0; i < count; ++i) {
		if (offset + 2 > size) return false;
		const uint16_t pathLen = static_cast<uint16_t>(data[offset] | (data[offset + 1] << 8));
		offset += 2;
		if (offset + pathLen + 8 > size) return false;
		std::wstring relPath = utf8ToWide(data + offset, pathLen);
		offset += pathLen;
		const uint64_t fileLen = readU64(data + offset);
		offset += 8;
		if (offset + fileLen > size) return false;
		for (wchar_t &ch : relPath) {
			if (ch == L'/') ch = L'\\';
		}
		const std::wstring fullPath = joinPath(targetDir, relPath);
		const size_t slash = fullPath.find_last_of(L'\\');
		if (slash != std::wstring::npos && !ensureDir(fullPath.substr(0, slash))) return false;
		HANDLE h = CreateFileW(fullPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
		                       FILE_ATTRIBUTE_NORMAL, nullptr);
		if (h == INVALID_HANDLE_VALUE) return false;
		size_t written = 0;
		while (written < fileLen) {
			const DWORD chunk = static_cast<DWORD>(
			    (fileLen - written) > 0x100000 ? 0x100000 : (fileLen - written));
			DWORD wrote = 0;
			if (!WriteFile(h, data + offset + written, chunk, &wrote, nullptr) || wrote == 0) {
				CloseHandle(h);
				return false;
			}
			written += wrote;
		}
		CloseHandle(h);
		offset += static_cast<size_t>(fileLen);
	}
	return true;
}

// 解包到带版本号的缓存目录，返回主程序所在目录；失败返回空字符串。
std::wstring prepareRuntime() {
	HINSTANCE self = GetModuleHandleW(nullptr);
	HRSRC res = FindResourceW(self, kResourceName, MAKEINTRESOURCEW(10) /* RT_RCDATA */);
	if (!res) return std::wstring();
	const DWORD resSize = SizeofResource(self, res);
	HGLOBAL resData = LoadResource(self, res);
	if (!resData || resSize == 0) return std::wstring();
	const auto *data = static_cast<const unsigned char *>(LockResource(resData));
	if (!data) return std::wstring();

	wchar_t localAppData[MAX_PATH] = {0};
	DWORD len = GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, MAX_PATH);
	std::wstring base;
	if (len > 0 && len < MAX_PATH) {
		base = joinPath(localAppData, L"ZETAIClipboard");
	} else {
		wchar_t tempDir[MAX_PATH] = {0};
		GetTempPathW(MAX_PATH, tempDir);
		base = joinPath(tempDir, L"ZETAIClipboard");
	}
	if (!ensureDir(base)) return std::wstring();

	const std::wstring finalDir = joinPath(base, std::wstring(L"app-") + kBuildId);
	const std::wstring marker = joinPath(finalDir, L".ready");
	if (fileExists(marker)) return finalDir;

	const std::wstring tmpDir = joinPath(
	    base, std::wstring(L"app-") + kBuildId + L".tmp-" + std::to_wstring(GetCurrentProcessId()));
	removeTree(tmpDir);
	if (!ensureDir(tmpDir)) return std::wstring();
	if (!extractBundle(data, resSize, tmpDir)) {
		removeTree(tmpDir);
		return std::wstring();
	}
	const std::wstring tmpMarker = joinPath(tmpDir, L".ready");
	HANDLE h = CreateFileW(tmpMarker.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
	                       FILE_ATTRIBUTE_NORMAL, nullptr);
	if (h != INVALID_HANDLE_VALUE) CloseHandle(h);

	if (dirExists(finalDir)) {
		removeTree(finalDir);
	}
	if (MoveFileExW(tmpDir.c_str(), finalDir.c_str(), 0)) {
		return finalDir;
	}
	// 可能被另一个实例抢先完成了解包
	if (fileExists(marker.c_str())) {
		removeTree(tmpDir);
		return finalDir;
	}
	return tmpDir;
}

// 取原始命令行中除程序名之外的参数部分。
std::wstring commandLineArgs() {
	LPCWSTR cmd = GetCommandLineW();
	if (!cmd) return std::wstring();
	LPCWSTR p = cmd;
	while (*p == L' ' || *p == L'\t') ++p;
	if (*p == L'"') {
		++p;
		while (*p && *p != L'"') ++p;
		if (*p == L'"') ++p;
	} else {
		while (*p && *p != L' ' && *p != L'\t') ++p;
	}
	return p;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
	const std::wstring runtimeDir = prepareRuntime();
	if (runtimeDir.empty()) {
		showError(L"初始化运行环境失败：无法释放程序文件。\n请检查磁盘空间或安全软件拦截后重试。");
		return 1;
	}
	const std::wstring exePath = joinPath(runtimeDir, kInnerExe);
	if (!fileExists(exePath)) {
		showError(L"初始化运行环境失败：缺少主程序文件。");
		return 1;
	}

	std::wstring cmdLine = L"\"" + exePath + L"\"";
	const std::wstring args = commandLineArgs();
	if (!args.empty()) cmdLine += L" " + args;

	STARTUPINFOW si{};
	si.cb = sizeof(si);
	PROCESS_INFORMATION pi{};
	const BOOL ok = CreateProcessW(exePath.c_str(), &cmdLine[0], nullptr, nullptr, FALSE, 0,
	                               nullptr, runtimeDir.c_str(), &si, &pi);
	if (!ok) {
		showError(L"启动 ZETAI 剪切板失败，错误码：" + std::to_wstring(GetLastError()));
		return 1;
	}
	CloseHandle(pi.hThread);
	CloseHandle(pi.hProcess);
	return 0;
}
