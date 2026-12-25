// ZETAI 剪切板 Windows 安装程序
// 内嵌完整运行包（与单文件启动器相同的 ZTAP1 归档），启动后由用户选择
// 程序文件的释放目录，再把全部文件解压到该目录，可选创建快捷方式并启动程序。
//
// 静默模式（用于脚本部署/测试）：
//   ZETAIClipboard-Setup.exe --silent [--dir <释放目录>]

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif

#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>

#include <cstdint>
#include <cstring>
#include <cwchar>
#include <functional>
#include <string>
#include <vector>

namespace {

const wchar_t kResourceName[] = L"ZETAIBUNDLE";
const wchar_t kInnerExe[] = L"ZETAIClipboard.exe";
const wchar_t kAppTitle[] = L"ZETAI剪切板";
const wchar_t kShortcutName[] = L"ZETAI剪切板.lnk";

enum : int {
	IDC_EDIT_PATH = 1001,
	IDC_BTN_BROWSE,
	IDC_CHK_DESKTOP,
	IDC_CHK_STARTMENU,
	IDC_CHK_RUN,
	IDC_BTN_INSTALL,
	IDC_BTN_CANCEL,
	IDC_STATUS,
};

struct ExtractResult {
	bool ok = true;
	std::wstring error;
};

HINSTANCE g_inst = nullptr;
HWND g_hwnd = nullptr;
HWND g_edit = nullptr;
HWND g_status = nullptr;
HWND g_btnInstall = nullptr;
HWND g_btnBrowse = nullptr;
HWND g_btnCancel = nullptr;
HFONT g_font = nullptr;
HFONT g_titleFont = nullptr;
bool g_busy = false;

const unsigned char *g_bundleData = nullptr;
size_t g_bundleSize = 0;

// ---------- 通用工具 ----------

std::wstring trimText(const std::wstring &text) {
	size_t begin = 0;
	size_t end = text.size();
	while (begin < end && (text[begin] == L' ' || text[begin] == L'\t' || text[begin] == L'\r' ||
						  text[begin] == L'\n')) {
		++begin;
	}
	while (end > begin && (text[end - 1] == L' ' || text[end - 1] == L'\t' || text[end - 1] == L'\r' ||
						  text[end - 1] == L'\n')) {
		--end;
	}
	return text.substr(begin, end - begin);
}

std::wstring win32ErrorText(DWORD code) {
	wchar_t *buffer = nullptr;
	FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
				   nullptr, code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
				   reinterpret_cast<LPWSTR>(&buffer), 0, nullptr);
	std::wstring text = buffer ? buffer : L"";
	if (buffer) LocalFree(buffer);
	while (!text.empty() && (text.back() == L'\r' || text.back() == L'\n' || text.back() == L' ')) {
		text.pop_back();
	}
	return text;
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
	if (pos != std::wstring::npos) {
		std::wstring parent;
		if (pos == 2 && path.size() > 2 && path[1] == L':') parent = path.substr(0, 3);
		else parent = path.substr(0, pos);
		if (!parent.empty() && !ensureDir(parent)) return false;
	}
	if (CreateDirectoryW(path.c_str(), nullptr)) return true;
	return GetLastError() == ERROR_ALREADY_EXISTS && dirExists(path);
}

// 规范化用户输入的目录：去空白/引号、展开环境变量、统一反斜杠、去末尾斜杠
std::wstring normalizeDirPath(const std::wstring &raw) {
	std::wstring text = trimText(raw);
	if (text.size() >= 2 && text.front() == L'"' && text.back() == L'"') {
		text = trimText(text.substr(1, text.size() - 2));
	}
	if (text.empty()) return text;
	wchar_t buffer[32768] = {0};
	const DWORD len = ExpandEnvironmentStringsW(text.c_str(), buffer, 32768);
	if (len > 0 && len <= 32768) text = buffer;
	for (wchar_t &ch : text) {
		if (ch == L'/') ch = L'\\';
	}
	while (text.size() > 3 && text.back() == L'\\') text.pop_back();
	if (text.size() == 2 && text[1] == L':') text += L'\\';
	return text;
}

bool isAbsoluteLocalPath(const std::wstring &path) {
	if (path.size() >= 3 && iswalpha(path[0]) && path[1] == L':' && path[2] == L'\\') return true;
	if (path.size() >= 2 && path[0] == L'\\' && path[1] == L'\\') return true;
	return false;
}

std::wstring getEditText() {
	if (!g_edit) return std::wstring();
	const int len = GetWindowTextLengthW(g_edit);
	std::wstring text(static_cast<size_t>(len) + 1, L'\0');
	const int copied = GetWindowTextW(g_edit, &text[0], len + 1);
	text.resize(copied > 0 ? static_cast<size_t>(copied) : 0);
	return text;
}

std::wstring knownFolder(REFKNOWNFOLDERID id) {
	PWSTR path = nullptr;
	std::wstring out;
	if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &path)) && path) {
		out = path;
		CoTaskMemFree(path);
	}
	return out;
}

std::wstring defaultInstallDir() {
	std::wstring base = knownFolder(FOLDERID_LocalAppData);
	if (base.empty()) {
		wchar_t buffer[MAX_PATH] = {0};
		const DWORD len = GetEnvironmentVariableW(L"LOCALAPPDATA", buffer, MAX_PATH);
		if (len > 0 && len < MAX_PATH) base = buffer;
	}
	return base + L"\\Programs\\ZETAIClipboard";
}

// ---------- 内嵌包解析与释放 ----------

bool loadBundle() {
	if (g_bundleData) return true;
	HINSTANCE self = GetModuleHandleW(nullptr);
	HRSRC res = FindResourceW(self, kResourceName, MAKEINTRESOURCEW(10) /* RT_RCDATA */);
	if (!res) return false;
	const DWORD size = SizeofResource(self, res);
	HGLOBAL handle = LoadResource(self, res);
	if (!handle || size == 0) return false;
	void *ptr = LockResource(handle);
	if (!ptr) return false;
	g_bundleData = static_cast<const unsigned char *>(ptr);
	g_bundleSize = size;
	return true;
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
	const int need =
		MultiByteToWideChar(CP_UTF8, 0, reinterpret_cast<const char *>(data), static_cast<int>(len), nullptr, 0);
	if (need <= 0) return std::wstring();
	std::wstring out(static_cast<size_t>(need), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, reinterpret_cast<const char *>(data), static_cast<int>(len), &out[0], need);
	return out;
}

// 把内嵌归档解压到 dir，progress(当前文件序号, 总数) 用于界面提示
ExtractResult extractTo(const std::wstring &dir, const std::function<void(int, int)> &progress) {
	ExtractResult result;
	if (!g_bundleData || g_bundleSize < 12) {
		result.ok = false;
		result.error = L"安装包数据缺失或已损坏。";
		return result;
	}
	static const unsigned char kMagic[8] = {'Z', 'T', 'A', 'P', '1', 0, 0, 0};
	if (memcmp(g_bundleData, kMagic, 8) != 0) {
		result.ok = false;
		result.error = L"安装包格式不正确。";
		return result;
	}
	const uint32_t count = readU32(g_bundleData + 8);
	if (!ensureDir(dir)) {
		result.ok = false;
		result.error = L"无法创建目录：" + dir + L"\n（" + win32ErrorText(GetLastError()) +
					   L"）\n\n请检查路径是否合法以及是否有写入权限。";
		return result;
	}
	size_t offset = 12;
	for (uint32_t i = 0; i < count; ++i) {
		if (offset + 2 > g_bundleSize) {
			result.ok = false;
			result.error = L"安装包数据不完整，请重新下载安装程序。";
			return result;
		}
		const uint16_t pathLen = static_cast<uint16_t>(g_bundleData[offset] | (g_bundleData[offset + 1] << 8));
		offset += 2;
		if (offset + pathLen + 8 > g_bundleSize) {
			result.ok = false;
			result.error = L"安装包数据不完整，请重新下载安装程序。";
			return result;
		}
		std::wstring relPath = utf8ToWide(g_bundleData + offset, pathLen);
		offset += pathLen;
		const uint64_t fileLen = readU64(g_bundleData + offset);
		offset += 8;
		if (fileLen > g_bundleSize || offset + fileLen > g_bundleSize) {
			result.ok = false;
			result.error = L"安装包数据不完整，请重新下载安装程序。";
			return result;
		}
		if (progress) progress(static_cast<int>(i) + 1, static_cast<int>(count));

		for (wchar_t &ch : relPath) {
			if (ch == L'/') ch = L'\\';
		}
		const std::wstring fullPath = dir + L"\\" + relPath;
		const size_t slash = fullPath.find_last_of(L'\\');
		if (slash != std::wstring::npos && !ensureDir(fullPath.substr(0, slash))) {
			result.ok = false;
			result.error = L"无法创建目录：" + fullPath.substr(0, slash) + L"\n（" +
						   win32ErrorText(GetLastError()) + L"）";
			return result;
		}
		SetFileAttributesW(fullPath.c_str(), FILE_ATTRIBUTE_NORMAL);
		HANDLE handle = CreateFileW(fullPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
									FILE_ATTRIBUTE_NORMAL, nullptr);
		if (handle == INVALID_HANDLE_VALUE) {
			result.ok = false;
			result.error = L"无法写入文件：" + fullPath + L"\n（" + win32ErrorText(GetLastError()) +
						   L"）\n\n请确认程序没有正在运行，且目标目录有写入权限。";
			return result;
		}
		size_t written = 0;
		while (written < fileLen) {
			const DWORD chunk = static_cast<DWORD>(
				(fileLen - written) > 0x100000 ? 0x100000 : (fileLen - written));
			DWORD wrote = 0;
			if (!WriteFile(handle, g_bundleData + offset + written, chunk, &wrote, nullptr) || wrote == 0) {
				const DWORD err = GetLastError();
				CloseHandle(handle);
				result.ok = false;
				result.error = L"写入文件失败：" + fullPath + L"\n（" + win32ErrorText(err) + L"）";
				return result;
			}
			written += wrote;
		}
		CloseHandle(handle);
		offset += static_cast<size_t>(fileLen);
	}
	return result;
}

// ---------- 快捷方式与启动 ----------

bool createShortcut(const std::wstring &lnkPath, const std::wstring &target, const std::wstring &workDir) {
	IShellLinkW *link = nullptr;
	if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW,
								reinterpret_cast<void **>(&link)))) {
		return false;
	}
	link->SetPath(target.c_str());
	link->SetWorkingDirectory(workDir.c_str());
	link->SetDescription(L"ZETAI 剪切板");
	link->SetIconLocation(target.c_str(), 0);
	bool ok = false;
	IPersistFile *persist = nullptr;
	if (SUCCEEDED(link->QueryInterface(IID_IPersistFile, reinterpret_cast<void **>(&persist)))) {
		ok = SUCCEEDED(persist->Save(lnkPath.c_str(), TRUE));
		persist->Release();
	}
	link->Release();
	return ok;
}

void launchApp(const std::wstring &dir) {
	const std::wstring exePath = dir + L"\\" + kInnerExe;
	if (!fileExists(exePath)) return;
	std::wstring cmdLine = L"\"" + exePath + L"\"";
	STARTUPINFOW si{};
	si.cb = sizeof(si);
	PROCESS_INFORMATION pi{};
	if (CreateProcessW(exePath.c_str(), &cmdLine[0], nullptr, nullptr, FALSE, 0, nullptr, dir.c_str(), &si,
					   &pi)) {
		CloseHandle(pi.hThread);
		CloseHandle(pi.hProcess);
	}
}

// ---------- 文件夹选择对话框 ----------

bool pickFolder(HWND owner, std::wstring &picked) {
	IFileDialog *dialog = nullptr;
	if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_IFileDialog,
								reinterpret_cast<void **>(&dialog)))) {
		return false;
	}
	DWORD options = 0;
	if (SUCCEEDED(dialog->GetOptions(&options))) {
		dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST |
						   FOS_NOCHANGEDIR);
	}
	dialog->SetTitle(L"选择程序释放位置");
	dialog->SetOkButtonLabel(L"选择此文件夹");
	const std::wstring current = normalizeDirPath(getEditText());
	if (!current.empty()) {
		IShellItem *startItem = nullptr;
		if (SUCCEEDED(SHCreateItemFromParsingName(current.c_str(), nullptr, IID_IShellItem,
												  reinterpret_cast<void **>(&startItem))) &&
			startItem) {
			dialog->SetFolder(startItem);
			startItem->Release();
		}
	}
	bool ok = false;
	if (SUCCEEDED(dialog->Show(owner))) {
		IShellItem *result = nullptr;
		if (SUCCEEDED(dialog->GetResult(&result)) && result) {
			PWSTR path = nullptr;
			if (SUCCEEDED(result->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
				picked = path;
				CoTaskMemFree(path);
				ok = true;
			}
			result->Release();
		}
	}
	dialog->Release();
	return ok;
}

// ---------- 界面 ----------

HWND makeControl(const wchar_t *cls, const wchar_t *text, DWORD exStyle, DWORD style, int x, int y, int w,
				 int h, int id) {
	HWND control = CreateWindowExW(exStyle, cls, text, style | WS_CHILD | WS_VISIBLE, x, y, w, h, g_hwnd,
								   reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), g_inst, nullptr);
	if (control && g_font) SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(g_font), TRUE);
	return control;
}

void createControls(HWND hwnd) {
	g_font = CreateFontW(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
						 CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
						 L"Microsoft YaHei UI");
	g_titleFont = CreateFontW(-20, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
							  OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
							  DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");

	HWND title = makeControl(L"STATIC", L"ZETAI剪切板 安装", 0, SS_LEFT, 20, 18, 500, 30, 0);
	if (title && g_titleFont) SendMessageW(title, WM_SETFONT, reinterpret_cast<WPARAM>(g_titleFont), TRUE);

	makeControl(L"STATIC", L"请选择程序文件的释放位置，安装程序会把全部程序文件解压到该目录：", 0, SS_LEFT,
				20, 54, 500, 20, 0);

	g_edit = makeControl(L"EDIT", L"", WS_EX_CLIENTEDGE, ES_AUTOHSCROLL, 20, 84, 426, 26, IDC_EDIT_PATH);
	g_btnBrowse = makeControl(L"BUTTON", L"浏览...", 0, BS_PUSHBUTTON | WS_TABSTOP, 454, 83, 66, 28,
							  IDC_BTN_BROWSE);

	HWND chkDesktop = makeControl(L"BUTTON", L"创建桌面快捷方式", 0, BS_AUTOCHECKBOX | WS_TABSTOP, 20, 126,
								  156, 22, IDC_CHK_DESKTOP);
	HWND chkStart = makeControl(L"BUTTON", L"创建开始菜单快捷方式", 0, BS_AUTOCHECKBOX | WS_TABSTOP, 184,
								126, 172, 22, IDC_CHK_STARTMENU);
	HWND chkRun = makeControl(L"BUTTON", L"安装完成后启动程序", 0, BS_AUTOCHECKBOX | WS_TABSTOP, 364, 126,
							  156, 22, IDC_CHK_RUN);
	SendMessageW(chkDesktop, BM_SETCHECK, BST_CHECKED, 0);
	SendMessageW(chkStart, BM_SETCHECK, BST_CHECKED, 0);
	SendMessageW(chkRun, BM_SETCHECK, BST_CHECKED, 0);

	g_status = makeControl(L"STATIC", L"", 0, SS_LEFT | SS_ENDELLIPSIS, 20, 166, 500, 20, IDC_STATUS);

	g_btnCancel = makeControl(L"BUTTON", L"取消", 0, BS_PUSHBUTTON | WS_TABSTOP, 336, 208, 82, 32,
							  IDC_BTN_CANCEL);
	g_btnInstall = makeControl(L"BUTTON", L"安装", 0, BS_DEFPUSHBUTTON | WS_TABSTOP, 428, 208, 92, 32,
							   IDC_BTN_INSTALL);

	SetWindowTextW(g_edit, defaultInstallDir().c_str());
}

void setBusy(bool busy) {
	g_busy = busy;
	EnableWindow(g_edit, !busy);
	EnableWindow(g_btnBrowse, !busy);
	EnableWindow(g_btnInstall, !busy);
	EnableWindow(g_btnCancel, !busy);
}

void onBrowse(HWND hwnd) {
	if (g_busy) return;
	std::wstring picked;
	if (pickFolder(hwnd, picked)) SetWindowTextW(g_edit, picked.c_str());
}

void startInstall(HWND hwnd) {
	if (g_busy) return;
	const std::wstring dir = normalizeDirPath(getEditText());
	if (dir.empty()) {
		MessageBoxW(hwnd, L"请选择程序释放位置。", kAppTitle, MB_ICONWARNING | MB_OK);
		SetFocus(g_edit);
		return;
	}
	if (!isAbsoluteLocalPath(dir)) {
		MessageBoxW(hwnd, L"请输入完整的绝对路径，例如 D:\\Tools\\ZETAIClipboard。", kAppTitle,
					MB_ICONWARNING | MB_OK);
		SetFocus(g_edit);
		return;
	}
	if (!loadBundle()) {
		MessageBoxW(hwnd, L"安装包资源缺失，无法继续安装。", kAppTitle, MB_ICONERROR | MB_OK);
		return;
	}
	setBusy(true);
	SetWindowTextW(g_status, L"正在释放程序文件...");
	UpdateWindow(g_status);

	const ExtractResult result = extractTo(dir, [](int done, int total) {
		wchar_t buffer[128] = {0};
		swprintf(buffer, 128, L"正在释放程序文件 (%d/%d)...", done, total);
		SetWindowTextW(g_status, buffer);
		UpdateWindow(g_status);
	});
	if (!result.ok) {
		setBusy(false);
		SetWindowTextW(g_status, L"安装失败");
		MessageBoxW(hwnd, result.error.c_str(), L"安装失败", MB_ICONERROR | MB_OK);
		return;
	}

	const std::wstring exePath = dir + L"\\" + kInnerExe;
	std::wstring warnings;
	if (SendMessageW(GetDlgItem(hwnd, IDC_CHK_DESKTOP), BM_GETCHECK, 0, 0) == BST_CHECKED) {
		const std::wstring folder = knownFolder(FOLDERID_Desktop);
		if (folder.empty() || !ensureDir(folder) ||
			!createShortcut(folder + L"\\" + kShortcutName, exePath, dir)) {
			warnings += L"\n- 桌面快捷方式创建失败";
		}
	}
	if (SendMessageW(GetDlgItem(hwnd, IDC_CHK_STARTMENU), BM_GETCHECK, 0, 0) == BST_CHECKED) {
		const std::wstring folder = knownFolder(FOLDERID_Programs);
		if (folder.empty() || !ensureDir(folder) ||
			!createShortcut(folder + L"\\" + kShortcutName, exePath, dir)) {
			warnings += L"\n- 开始菜单快捷方式创建失败";
		}
	}
	const bool shouldRun =
		SendMessageW(GetDlgItem(hwnd, IDC_CHK_RUN), BM_GETCHECK, 0, 0) == BST_CHECKED;

	setBusy(false);
	SetWindowTextW(g_status, L"安装完成");
	const std::wstring message = L"安装完成，程序文件已释放到：\n" + dir +
								 (warnings.empty() ? L"" : L"\n\n以下操作未成功：" + warnings);
	MessageBoxW(hwnd, message.c_str(), L"安装完成", MB_ICONINFORMATION | MB_OK);
	if (shouldRun) launchApp(dir);
	DestroyWindow(hwnd);
}

LRESULT CALLBACK wndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
	switch (message) {
		case WM_CREATE:
			g_hwnd = hwnd;
			createControls(hwnd);
			SetFocus(g_edit);
			return 0;
		case WM_CTLCOLORSTATIC: {
			HDC hdc = reinterpret_cast<HDC>(wParam);
			SetBkMode(hdc, TRANSPARENT);
			return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_BTNFACE));
		}
		case WM_COMMAND: {
			const int id = LOWORD(wParam);
			const int code = HIWORD(wParam);
			if (code == BN_CLICKED) {
				if (id == IDC_BTN_BROWSE) onBrowse(hwnd);
				else if (id == IDC_BTN_CANCEL) {
					if (!g_busy) DestroyWindow(hwnd);
				} else if (id == IDC_BTN_INSTALL) {
					startInstall(hwnd);
				}
			}
			return 0;
		}
		case WM_CLOSE:
			if (!g_busy) DestroyWindow(hwnd);
			return 0;
		case WM_DESTROY:
			if (g_font) DeleteObject(g_font);
			if (g_titleFont) DeleteObject(g_titleFont);
			g_hwnd = nullptr;
			PostQuitMessage(0);
			return 0;
		default:
			return DefWindowProcW(hwnd, message, wParam, lParam);
	}
}

// ---------- 静默安装 ----------

void writeStderr(const std::wstring &text) {
	HANDLE err = GetStdHandle(STD_ERROR_HANDLE);
	if (!err || err == INVALID_HANDLE_VALUE) return;
	const std::wstring line = text + L"\r\n";
	const int len = WideCharToMultiByte(CP_UTF8, 0, line.c_str(), static_cast<int>(line.size()), nullptr, 0,
										nullptr, nullptr);
	if (len <= 0) return;
	std::string utf8(static_cast<size_t>(len), '\0');
	WideCharToMultiByte(CP_UTF8, 0, line.c_str(), static_cast<int>(line.size()), &utf8[0], len, nullptr, nullptr);
	DWORD written = 0;
	WriteFile(err, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
}

int runSilent(const std::wstring &rawDir) {
	const std::wstring dir = normalizeDirPath(rawDir.empty() ? defaultInstallDir() : rawDir);
	if (!isAbsoluteLocalPath(dir)) {
		writeStderr(L"无效的释放目录：" + rawDir);
		return 2;
	}
	if (!loadBundle()) {
		writeStderr(L"安装包资源缺失。");
		return 3;
	}
	const ExtractResult result = extractTo(dir, nullptr);
	if (!result.ok) {
		writeStderr(result.error);
		return 1;
	}
	return 0;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int) {
	g_inst = hInstance;
	CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

	bool silent = false;
	std::wstring silentDir;
	int argc = 0;
	LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
	if (argv) {
		for (int i = 1; i < argc; ++i) {
			const std::wstring arg = argv[i];
			if (arg == L"--silent") {
				silent = true;
			} else if (arg == L"--dir" && i + 1 < argc) {
				silentDir = argv[++i];
			} else if (arg.rfind(L"--dir=", 0) == 0) {
				silentDir = arg.substr(6);
			}
		}
		LocalFree(argv);
	}
	if (silent) {
		const int code = runSilent(silentDir);
		CoUninitialize();
		return code;
	}

	const wchar_t kClassName[] = L"ZETAIClipboardSetup";
	WNDCLASSEXW wc{};
	wc.cbSize = sizeof(wc);
	wc.lpfnWndProc = wndProc;
	wc.hInstance = hInstance;
	wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(1));
	wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
	wc.lpszClassName = kClassName;
	if (!RegisterClassExW(&wc)) {
		CoUninitialize();
		return 1;
	}

	const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
	RECT rc = {0, 0, 540, 258};
	AdjustWindowRectEx(&rc, style, FALSE, 0);
	const int width = rc.right - rc.left;
	const int height = rc.bottom - rc.top;
	const int x = (GetSystemMetrics(SM_CXSCREEN) - width) / 2;
	const int y = (GetSystemMetrics(SM_CYSCREEN) - height) / 2;
	HWND hwnd = CreateWindowExW(0, kClassName, L"ZETAI剪切板 安装程序", style, x, y, width, height, nullptr,
								nullptr, hInstance, nullptr);
	if (!hwnd) {
		CoUninitialize();
		return 1;
	}
	ShowWindow(hwnd, SW_SHOW);
	UpdateWindow(hwnd);
	SetForegroundWindow(hwnd);

	MSG msg{};
	while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
		if (g_hwnd && msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE && !g_busy) {
			DestroyWindow(g_hwnd);
			continue;
		}
		if (g_hwnd && msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN && msg.hwnd == g_edit) {
			startInstall(g_hwnd);
			continue;
		}
		if (!g_hwnd || !IsDialogMessageW(g_hwnd, &msg)) {
			TranslateMessage(&msg);
			DispatchMessageW(&msg);
		}
	}
	CoUninitialize();
	return 0;
}
