#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include <shellapi.h>
#include <gdiplus.h>
#include <dshow.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <ksmedia.h>
#include <functiondiscoverykeys_devpkey.h>
#include <aclapi.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "resource.h"

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "strmiids.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "uuid.lib")
#pragma comment(lib, "propsys.lib")
#pragma comment(lib, "advapi32.lib")

enum class Tab {
	Record = 0,
	Devices = 1
};

enum WidgetId {
	ID_NONE = 0,
	ID_NAV_RECORD = 1001,
	ID_NAV_DEVICES = 1006,
	ID_NAV_FOLDER = 1003,
	ID_CHOOSE_FOLDER = 1004,
	ID_START_RECORD = 1005,
	ID_PAUSE_RECORD = 1007,
	ID_PRESET_1080_60 = 1009,
	ID_PRESET_1080_30 = 1010,
	ID_PRESET_720 = 1011,
	ID_PRESET_480 = 1012,
	ID_TOGGLE_WEBCAM = 1021,
	ID_TOGGLE_MIC = 1022,
	ID_REFRESH_DEVICES = 1023,
	ID_RESET_GAIN = 1024,
	ID_TOGGLE_MONITOR = 1025,
	ID_HK_START = 1031,
	ID_HK_PAUSE = 1032,
	ID_HK_STOP = 1033,
	ID_WIN_MIN = 1101,
	ID_WIN_MAX = 1102,
	ID_WIN_CLOSE = 1103,
	ID_SCALE_DOWN = 1104,
	ID_SCALE_RESET = 1105,
	ID_SCALE_UP = 1106,
	ID_LANG_TOGGLE = 1107,
	// Dropdown IDs
	ID_DD_FORMAT = 2001,
	ID_DD_FPS = 2002,
	ID_DD_RES = 2003,
	ID_DD_WEBCAM = 2007,
	ID_DD_CAMPOS = 2008,
	ID_DD_CAMSIZE = 2009,
	ID_DD_MIC = 2010
};

enum class BtnKind {
	TitleMin,
	TitleMax,
	TitleClose,
	Scale,
	Nav,
	Primary,
	Outline,
	Dark,
	Preset,
	Toggle,
	Hotkey
};

struct UiButton {
	int id = ID_NONE;
	Gdiplus::RectF rect;
	std::wstring text;
	BtnKind kind = BtnKind::Dark;
	bool active = false;
	bool toggleOn = false;
};

struct UiDropdown {
	int id = ID_NONE;
	Gdiplus::RectF rect;
	std::wstring label;
	std::vector<std::wstring> options;
	int selected = 0;

	std::wstring Current() const {
		if (options.empty()) return L"";
		int idx = std::clamp(selected, 0, (int)options.size() - 1);
		return options[idx];
	}
};

struct EditFrame {
	HWND hwnd = nullptr;
	Gdiplus::RectF rect;
};

struct EncoderCaps {
	bool checked = false;
	bool hasLibx264 = false;
	bool hasOpenH264 = false;
	bool hasH264Mf = false;
	bool hasH264Amf = false;
	bool hasH264Nvenc = false;
	bool hasH264Qsv = false;
	bool hasVp9 = false;
	bool hasVp8 = false;
	bool hasOpus = false;
	bool hasAac = false;
	bool hasVorbis = false;
	// Encoder de hardware escolhido para gravar em tempo real (ex.: h264_amf).
	// Fica vazio quando nÃ£o hÃ¡ nenhum encoder de hardware funcional.
	std::wstring realtimeEncoder;
};

struct HotkeyBinding {
	UINT mods = 0;
	UINT vk = 0;
};

struct RecordLaunchParams {
	std::wstring ffmpeg;
	std::wstring command;
	std::wstring loopbackPipeName;
	UINT loopbackSampleRate = 48000;
};

struct LoopbackCaptureParams {
	HANDLE pipe = INVALID_HANDLE_VALUE;
	HANDLE stopEvent = nullptr;
	HANDLE startupEvent = nullptr;
	UINT expectedSampleRate = 0;
	HRESULT startupResult = E_PENDING;
	volatile LONG runtimeResult = S_OK;
};

static HINSTANCE g_hInstance = nullptr;
static HWND g_main = nullptr;
static ULONG_PTR g_gdiplusToken = 0;

static Tab g_activeTab = Tab::Record;
static HFONT g_editFont = nullptr;
static int g_lastEditFontH = 0;

// Text input EDIT controls
static HWND g_saveFolder = nullptr;

// Dropdowns
static UiDropdown g_ddFormat{ ID_DD_FORMAT, {}, L"FORMATO", { L"MP4", L"MKV", L"WEBM" }, 0 };
static UiDropdown g_ddFps{ ID_DD_FPS, {}, L"FPS", { L"15", L"24", L"30", L"60" }, 2 };
static UiDropdown g_ddRes{ ID_DD_RES, {}, L"RESOLU\u00C7\u00C3O", { L"Tela original", L"1920 x 1080", L"1280 x 720", L"854 x 480" }, 0 };

static UiDropdown g_ddWebcam{ ID_DD_WEBCAM, {}, L"DISPOSITIVO DE V\u00CDDEO", {}, 0 };
static UiDropdown g_ddCamPos{ ID_DD_CAMPOS, {}, L"POSI\u00C7\u00C3O NA TELA", { L"Inferior direito", L"Inferior esquerdo", L"Superior direito", L"Superior esquerdo", L"Personalizada" }, 0 };
static UiDropdown g_ddCamSize{ ID_DD_CAMSIZE, {}, L"TAMANHO", { L"Pequena (240px)", L"M\u00E9dia (320px)", L"Grande (420px)" }, 1 };
static UiDropdown g_ddMic{ ID_DD_MIC, {}, L"DISPOSITIVO DE \u00C1UDIO", {}, 0 };

static int g_openDropdownId = ID_NONE;
static int g_hoverId = ID_NONE;
static int g_hoverOptionIdx = -1;
static bool g_trackingMouse = false;

// Recording / Devices / Hotkeys state
static bool g_webcamEnabled = false;
static bool g_micEnabled = true;
static int g_micGainPercent = 100;
static bool g_draggingGain = false;
static Gdiplus::RectF g_gainSliderRect;
static bool g_monitorMic = false;
static std::wstring g_statusText = L"Pronto para gravar";
static std::vector<std::wstring> g_webcamDevices;
static std::vector<std::wstring> g_micDevices;
static EncoderCaps g_caps;

// Webcam preview / custom position (preview window is captured by gdigrab, so position is live)
static HWND g_camPreviewWnd = nullptr;
static bool g_camPreviewDragging = false;
static POINT g_camPreviewDragOffset = {};
static int g_camCustomX = -1;
static int g_camCustomY = -1;
static int g_camPreviewW = 320;
static int g_camPreviewH = 240;
static std::wstring g_camPreviewDevice;
static bool g_camPreviewUserHidden = false; // user closed preview; webcam capture can still run
static IGraphBuilder* g_camGraph = nullptr;
static IMediaControl* g_camControl = nullptr;
static IVideoWindow* g_camVideoWindow = nullptr;
static IBaseFilter* g_camSourceFilter = nullptr;
static const wchar_t* kCamPreviewClass = L"LeafCamPreviewWnd";
static HWND g_camHudWnd = nullptr;
static const int kCamPreviewPad = 2; // thin gray border
static const int kCamHudH = 24;

static HotkeyBinding g_hkStart{ 0, VK_F9 };
static HotkeyBinding g_hkPause{ 0, VK_F10 };
static HotkeyBinding g_hkStop{ 0, VK_F11 };
static int g_capturingHotkey = 0; // 0=none, 1=start, 2=pause, 3=stop

static bool g_isRecording = false;
static bool g_isPaused = false;
static bool g_isStopping = false;
static HANDLE g_ffmpegProcess = nullptr;
static HANDLE g_ffmpegInput = nullptr;
static HANDLE g_ffmpegErrRead = nullptr;
static HANDLE g_loopbackStopEvent = nullptr;
static std::wstring g_lastRecording;
static std::string g_lastFfmpegError;
static bool g_trayIconAdded = false;
static bool g_uiScaleSaveWarningShown = false;
static std::wstring g_pendingSavedMic;
static std::wstring g_pendingSavedWebcam;
static std::wstring g_pendingSavedFolder;
static HANDLE g_prewarmThread = nullptr;

// Mic monitor (listen-to-self)
static HANDLE g_micMonitorThread = nullptr;
static HANDLE g_micMonitorStopEvent = nullptr;
static std::wstring g_micMonitorDevice;

// Layout & Scaling
static std::vector<UiButton> g_buttons;
static std::vector<UiDropdown*> g_visibleDropdowns;
static std::vector<EditFrame> g_editFrames;
static float g_uiScale = 1.0f;
static float g_effScale = 1.0f;
// Posicao/tamanho da janela principal salvos entre execucoes (-1 = sem valor salvo).
static int g_winX = -1;
static int g_winY = -1;
static int g_winW = -1;
static int g_winH = -1;
static bool g_winMaximized = false;
// Idioma selecionado no botao ao lado do HUD de escala (false=ingles, true=portugues).
// O app inicia em ingles por padrao (pedido do usuario).
static bool g_langBr = false;

// Traducao: os textos internos ficam em portugues e sao traduzidos na exibicao.
// Quando g_langBr == true o texto original (PT-BR) e retornado.
static const wchar_t* Tr(const wchar_t* pt) {
	if (g_langBr || !pt) return pt;
	struct Pair { const wchar_t* pt; const wchar_t* en; };
	static const Pair map[] = {
		// Labels de dropdown
		{ L"FORMATO", L"FORMAT" },
		{ L"RESOLU\u00C7\u00C3O", L"RESOLUTION" },
		{ L"DISPOSITIVO DE V\u00CDDEO", L"VIDEO DEVICE" },
		{ L"POSI\u00C7\u00C3O NA TELA", L"SCREEN POSITION" },
		{ L"TAMANHO", L"SIZE" },
		{ L"DISPOSITIVO DE \u00C1UDIO", L"AUDIO DEVICE" },
		// Opcoes de dropdown
		{ L"Tela original", L"Original screen" },
		{ L"Inferior direito", L"Bottom right" },
		{ L"Inferior esquerdo", L"Bottom left" },
		{ L"Superior direito", L"Top right" },
		{ L"Superior esquerdo", L"Top left" },
		{ L"Pequena (240px)", L"Small (240px)" },
		{ L"M\u00E9dia (320px)", L"Medium (320px)" },
		{ L"Grande (420px)", L"Large (420px)" },
		{ L"Nenhuma webcam encontrada", L"No webcam found" },
		{ L"Nenhum microfone encontrado", L"No microphone found" },
		// Navegacao
		{ L"Gravador", L"Recorder" },
		{ L"C\u00E2mera & Atalhos", L"Camera & Shortcuts" },
		{ L"Abrir pasta", L"Open folder" },
		// Botoes
		{ L"Escolher pasta", L"Choose folder" },
		{ L"Retomar", L"Resume" },
		{ L"Pausar", L"Pause" },
		{ L"Parando...", L"Stopping..." },
		{ L"Parar grava\u00E7\u00E3o", L"Stop recording" },
		{ L"Iniciar grava\u00E7\u00E3o", L"Start recording" },
		{ L"Atualizar dispositivos", L"Refresh devices" },
		{ L"Ativada", L"Enabled" },
		{ L"Desativada", L"Disabled" },
		{ L"Ativado", L"Enabled" },
		{ L"Desativado", L"Disabled" },
		{ L"Resetar 100%", L"Reset 100%" },
		{ L"Pressione uma tecla...", L"Press a key..." },
		{ L"Nenhum", L"None" },
		// Titulos
		{ L"Configura\u00E7\u00E3o R\u00E1pida", L"Quick settings" },
		{ L"Microfone", L"Microphone" },
		{ L"Ganho do Microfone", L"Microphone gain" },
		{ L"Ouvir meu microfone", L"Listen to my microphone" },
		{ L"Atalhos de Teclado (Globais)", L"Keyboard shortcuts (Global)" },
		{ L"Clique em um bot\u00E3o para trocar a tecla", L"Click a button to change the key" },
		{ L"100% (Padr\u00E3o)", L"100% (Default)" },
		// Status
		{ L"Pronto para gravar", L"Ready to record" },
		{ L"Erro ao criar pipe da grava\u00E7\u00E3o", L"Failed to create recording pipe" },
		{ L"N\u00E3o foi poss\u00EDvel preparar o \u00E1udio do sistema", L"Could not prepare system audio" },
		{ L"Falha ao iniciar o FFmpeg", L"Failed to start FFmpeg" },
		{ L"Falha ao conectar a captura do \u00E1udio do sistema", L"Failed to connect system audio capture" },
		{ L"Falha ao iniciar o \u00E1udio do sistema", L"Failed to start system audio" },
		{ L"Falha ao iniciar a captura do \u00E1udio do sistema", L"Failed to start system audio capture" },
		{ L"N\u00E3o foi poss\u00EDvel iniciar o \u00E1udio do sistema", L"Could not start system audio" },
		{ L"Finalizando grava\u00E7\u00E3o...", L"Finishing recording..." },
		{ L"Grava\u00E7\u00E3o pausada", L"Recording paused" },
		{ L"Gravando...", L"Recording..." },
	};
	for (const Pair& p : map) {
		if (wcscmp(pt, p.pt) == 0) return p.en;
	}
	return pt;
}
static std::wstring TrW(const std::wstring& s) { return g_langBr ? s : std::wstring(Tr(s.c_str())); }

// Escolhe o texto conforme o idioma atual.
static const wchar_t* T(const wchar_t* pt, const wchar_t* en) { return g_langBr ? pt : en; }
static std::wstring TW(const wchar_t* pt, const wchar_t* en) { return g_langBr ? pt : en; }
static const char* TA(const char* pt, const char* en) { return g_langBr ? pt : en; }

static float S(float v) { return v * g_effScale; }
static float SideW() { return 248.0f * g_effScale; }
static float TitleH() { return 44.0f * g_effScale; }

typedef LONG(NTAPI* NtSuspendResumeFn)(HANDLE ProcessHandle);

static void SetProcessSuspended(HANDLE proc, bool suspend) {
	if (!proc) return;
	HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
	if (!ntdll) return;
	auto fn = (NtSuspendResumeFn)GetProcAddress(ntdll, suspend ? "NtSuspendProcess" : "NtResumeProcess");
	if (fn) fn(proc);
}

static std::wstring TrimW(const std::wstring& s) {
	size_t a = s.find_first_not_of(L" \t\r\n");
	if (a == std::wstring::npos) return L"";
	size_t b = s.find_last_not_of(L" \t\r\n");
	return s.substr(a, b - a + 1);
}

static std::wstring ToWide(const std::string& s) {
	if (s.empty()) return L"";
	int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
	std::wstring r(n > 0 ? n - 1 : 0, L'\0');
	if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, r.data(), n);
	return r;
}

static std::wstring GetTextW(HWND h) {
	if (!h) return L"";
	int n = GetWindowTextLengthW(h);
	std::wstring s(n, L'\0');
	if (n > 0) GetWindowTextW(h, s.data(), n + 1);
	return s;
}

static void SetTextW(HWND h, const std::wstring& s) {
	if (h) SetWindowTextW(h, s.c_str());
}

static std::wstring VideosFolderW() {
	PWSTR path = nullptr;
	std::wstring result;
	if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Videos, 0, nullptr, &path))) {
		result = path;
		CoTaskMemFree(path);
	}
	return result.empty() ? L"C:\\" : result;
}

static std::wstring BrowseFolderW(const wchar_t* title) {
	BROWSEINFOW bi = {};
	bi.hwndOwner = g_main;
	bi.lpszTitle = title;
	bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
	LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
	if (!pidl) return L"";
	wchar_t path[MAX_PATH] = {};
	SHGetPathFromIDListW(pidl, path);
	CoTaskMemFree(pidl);
	return path;
}

static std::wstring AppDataFolderW() {
	PWSTR path = nullptr;
	std::wstring result;
	if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &path))) {
		result = path;
		CoTaskMemFree(path);
	}
	if (result.empty()) return L"";
	return result + L"\\Leaf";
}

static void EnsurePrivateFolderAclW(const std::wstring& folder) {
	// Pasta privada do usuario: DACL protegido (sem heranca), acesso total
	// somente ao usuario atual e ao SYSTEM. Melhor esforco: se algo falhar,
	// a pasta mantem as ACLs herdadas do perfil do usuario.
	HANDLE token = nullptr;
	if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return;
	DWORD size = 0;
	GetTokenInformation(token, TokenUser, nullptr, 0, &size);
	std::vector<BYTE> buffer(size);
	PSID userSid = nullptr;
	if (size > 0 && GetTokenInformation(token, TokenUser, buffer.data(), size, &size)) {
		userSid = ((TOKEN_USER*)buffer.data())->User.Sid;
	}
	PSID systemSid = nullptr;
	SID_IDENTIFIER_AUTHORITY ntAuth = SECURITY_NT_AUTHORITY;
	if (!AllocateAndInitializeSid(&ntAuth, 1, SECURITY_LOCAL_SYSTEM_RID, 0, 0, 0, 0, 0, 0, 0, &systemSid)) systemSid = nullptr;
	if (userSid) {
		EXPLICIT_ACCESSW ea[2] = {};
		for (int i = 0; i < 2; ++i) {
			ea[i].grfAccessPermissions = FILE_ALL_ACCESS;
			ea[i].grfAccessMode = SET_ACCESS;
			ea[i].grfInheritance = NO_INHERITANCE;
			ea[i].Trustee.TrusteeForm = TRUSTEE_IS_SID;
			ea[i].Trustee.ptstrName = (LPWSTR)(i == 0 ? userSid : systemSid);
		}
		ea[0].Trustee.TrusteeType = TRUSTEE_IS_USER;
		ea[1].Trustee.TrusteeType = TRUSTEE_IS_WELL_KNOWN_GROUP;
		PACL acl = nullptr;
		DWORD count = systemSid ? 2 : 1;
		if (SetEntriesInAclW(count, ea, nullptr, &acl) == ERROR_SUCCESS) {
			SetNamedSecurityInfoW((LPWSTR)folder.c_str(), SE_FILE_OBJECT,
				DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
				nullptr, nullptr, acl, nullptr);
			LocalFree(acl);
		}
	}
	if (systemSid) FreeSid(systemSid);
	CloseHandle(token);
}

static std::wstring AppFolderW() {
	std::vector<wchar_t> path(32768);
	DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
	if (length == 0 || length >= path.size()) return L"";

	std::wstring result(path.data(), length);
	size_t slash = result.find_last_of(L"\\/");
	if (slash == std::wstring::npos) return L"";
	result.resize(slash);
	return result;
}

static std::wstring UiScaleConfigPathW() {
	// Caminho antigo (pasta do .exe). Mantido so como fonte de migracao:
	// dois .exe em pastas diferentes geravam dois .ini divergentes.
	std::wstring folder = AppFolderW();
	return folder.empty() ? L"" : folder + L"\\Leaf.ini";
}

// Copia um .ini da marca antiga (Aero Clips) para o caminho novo (Leaf),
// trocando o cabecalho da secao. Melhor esforco: se falhar, o app apenas
// comeca com os padroes.
static bool CopyLegacySettingsW(const std::wstring& src, const std::wstring& dst) {
	if (src.empty() || dst.empty() || src == dst) return false;
	if (GetFileAttributesW(src.c_str()) == INVALID_FILE_ATTRIBUTES) return false;
	HANDLE in = CreateFileW(src.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
		nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (in == INVALID_HANDLE_VALUE) return false;
	LARGE_INTEGER size = {};
	std::string data;
	if (GetFileSizeEx(in, &size) && size.QuadPart > 0 && size.QuadPart < 1024 * 1024) {
		data.resize((size_t)size.QuadPart);
		DWORD read = 0;
		if (!ReadFile(in, data.data(), (DWORD)data.size(), &read, nullptr)) data.clear();
		else data.resize(read);
	}
	CloseHandle(in);
	if (data.empty()) return false;
	size_t header = data.find("[AeroClips]");
	if (header != std::string::npos) data.replace(header, 11, "[Leaf]");
	HANDLE out = CreateFileW(dst.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
		FILE_ATTRIBUTE_NORMAL, nullptr);
	if (out == INVALID_HANDLE_VALUE) return false;
	DWORD written = 0;
	bool ok = WriteFile(out, data.data(), (DWORD)data.size(), &written, nullptr) != 0;
	CloseHandle(out);
	return ok;
}

static void MigrateLegacySettingsW(const std::wstring& path) {
	if (path.empty() || GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) return;
	std::wstring appFolder = AppFolderW();
	if (!appFolder.empty()) {
		if (path == appFolder + L"\\Leaf.ini" &&
			CopyLegacySettingsW(appFolder + L"\\Aero Clips.ini", path)) return;
	}
	std::wstring leafFolder = AppDataFolderW();
	size_t slash = leafFolder.find_last_of(L'\\');
	if (slash != std::wstring::npos) {
		std::wstring oldFolder = leafFolder.substr(0, slash) + L"\\Aero Clips";
		if (CopyLegacySettingsW(oldFolder + L"\\Aero Clips.ini", path)) return;
		if (CopyLegacySettingsW(oldFolder + L"\\Leaf.ini", path)) return;
	}
	if (!appFolder.empty()) CopyLegacySettingsW(appFolder + L"\\Aero Clips.ini", path);
}

static std::wstring SettingsPathW() {
	// Caminho estavel das configuracoes (%LOCALAPPDATA%\Leaf\Leaf.ini):
	// nao muda quando o .exe e movido/recompilado, entao o que o usuario
	// altera e sempre encontrado na proxima abertura.
	std::wstring folder = AppDataFolderW();
	if (folder.empty()) return UiScaleConfigPathW();
	CreateDirectoryW(folder.c_str(), nullptr);
	EnsurePrivateFolderAclW(folder);
	return folder + L"\\Leaf.ini";
}

static bool IsMicPlaceholderW(const std::wstring& s) {
	return s.empty() || s == L"Nenhum microfone encontrado" || s == L"No microphone found";
}
static bool IsWebcamPlaceholderW(const std::wstring& s) {
	return s.empty() || s == L"Nenhuma webcam encontrada" || s == L"No webcam found";
}

static std::string ToUtf8(const std::wstring& w) {
	if (w.empty()) return {};
	int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
	if (len <= 0) return {};
	std::string s(len, '\0');
	WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), s.data(), len, nullptr, nullptr);
	return s;
}
static std::wstring FromUtf8(const char* s) {
	if (!s || !*s) return {};
	int len = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
	if (len <= 1) return {};
	std::wstring w(len - 1, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, s, -1, w.data(), len);
	return w;
}
static std::string IniGetStr(const std::wstring& path, const wchar_t* key, const char* defVal = "") {
	char buf[4096] = {};
	GetPrivateProfileStringA("Leaf", ToUtf8(key).c_str(), defVal, buf, (DWORD)sizeof(buf), ToUtf8(path).c_str());
	return std::string(buf);
}
static void IniSetStr(const std::wstring& path, const wchar_t* key, const std::wstring& value) {
	WritePrivateProfileStringA("Leaf", ToUtf8(key).c_str(), ToUtf8(value).c_str(), ToUtf8(path).c_str());
}
static void IniSetInt(const std::wstring& path, const wchar_t* key, int value) {
	char buf[64]; sprintf_s(buf, "%d", value);
	WritePrivateProfileStringA("Leaf", ToUtf8(key).c_str(), buf, ToUtf8(path).c_str());
}
static int IniGetInt(const std::wstring& path, const wchar_t* key, int defVal) {
	return GetPrivateProfileIntA("Leaf", ToUtf8(key).c_str(), defVal, ToUtf8(path).c_str());
}
static int FindOptionIndex(const std::vector<std::wstring>& opts, const std::wstring& value) {
	for (int i = 0; i < (int)opts.size(); ++i) if (opts[i] == value) return i;
	return -1;
}

static void LoadSettings() {
	std::wstring path = SettingsPathW();
	MigrateLegacySettingsW(path);
	// Migracao: sem configuracoes no caminho estavel, le o .ini antigo da pasta do .exe.
	if (path.empty() || GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
		std::wstring legacy = UiScaleConfigPathW();
		if (!legacy.empty() && legacy != path && GetFileAttributesW(legacy.c_str()) != INVALID_FILE_ATTRIBUTES) path = legacy;
	}
	if (path.empty()) return;

	int percent = IniGetInt(path, L"UiScalePercent", 100);
	g_uiScale = std::clamp(percent / 100.0f, 0.75f, 1.50f);

	std::string lang = IniGetStr(path, L"Language", "en");
	g_langBr = (_stricmp(lang.c_str(), "pt-BR") == 0 || _stricmp(lang.c_str(), "pt_BR") == 0 || _stricmp(lang.c_str(), "pt") == 0);

	g_micGainPercent = std::clamp(IniGetInt(path, L"MicGainPercent", 100), 0, 200);
	g_camCustomX = IniGetInt(path, L"CamCustomX", -1);
	g_camCustomY = IniGetInt(path, L"CamCustomY", -1);
	g_camPreviewW = std::clamp(IniGetInt(path, L"CamPreviewW", 320), 180, 800);
	g_camPreviewH = std::clamp(IniGetInt(path, L"CamPreviewH", 240), 120, 800);

	g_ddFormat.selected = std::clamp(IniGetInt(path, L"FormatIdx", g_ddFormat.selected), 0, (int)g_ddFormat.options.size() - 1);
	g_ddFps.selected = std::clamp(IniGetInt(path, L"FpsIdx", g_ddFps.selected), 0, (int)g_ddFps.options.size() - 1);
	g_ddRes.selected = std::clamp(IniGetInt(path, L"ResIdx", g_ddRes.selected), 0, (int)g_ddRes.options.size() - 1);
	g_ddCamPos.selected = std::clamp(IniGetInt(path, L"CamPosIdx", g_ddCamPos.selected), 0, (int)g_ddCamPos.options.size() - 1);
	g_ddCamSize.selected = std::clamp(IniGetInt(path, L"CamSizeIdx", g_ddCamSize.selected), 0, (int)g_ddCamSize.options.size() - 1);
	g_webcamEnabled = IniGetInt(path, L"WebcamEnabled", g_webcamEnabled ? 1 : 0) != 0;
	g_micEnabled = IniGetInt(path, L"MicEnabled", g_micEnabled ? 1 : 0) != 0;
	g_monitorMic = IniGetInt(path, L"MonitorMic", g_monitorMic ? 1 : 0) != 0;
	g_activeTab = IniGetInt(path, L"ActiveTabIdx", 0) == 1 ? Tab::Devices : Tab::Record;

	g_winX = IniGetInt(path, L"WinX", -1);
	g_winY = IniGetInt(path, L"WinY", -1);
	g_winW = IniGetInt(path, L"WinW", -1);
	g_winH = IniGetInt(path, L"WinH", -1);
	g_winMaximized = IniGetInt(path, L"WinMaximized", 0) != 0;

	g_hkStart.mods = (UINT)IniGetInt(path, L"HkStartMods", (int)g_hkStart.mods);
	g_hkStart.vk = (UINT)IniGetInt(path, L"HkStartVk", (int)g_hkStart.vk);
	g_hkPause.mods = (UINT)IniGetInt(path, L"HkPauseMods", (int)g_hkPause.mods);
	g_hkPause.vk = (UINT)IniGetInt(path, L"HkPauseVk", (int)g_hkPause.vk);
	g_hkStop.mods = (UINT)IniGetInt(path, L"HkStopMods", (int)g_hkStop.mods);
	g_hkStop.vk = (UINT)IniGetInt(path, L"HkStopVk", (int)g_hkStop.vk);

	// Device names and save folder are applied after device enumeration / UI creation.
	g_pendingSavedMic = FromUtf8(IniGetStr(path, L"MicDevice", "").c_str());
	g_pendingSavedWebcam = FromUtf8(IniGetStr(path, L"WebcamDevice", "").c_str());
	g_pendingSavedFolder = FromUtf8(IniGetStr(path, L"SaveFolder", "").c_str());
}

static void SaveCamCustomPos() {
	if (!g_camPreviewWnd) return;
	// So captura a posicao manual quando o modo e "Personalizada": nos modos
	// predefinidos a janela segue o preset e nao deve sobrescrever o X/Y salvos.
	// (Durante o arrasto, MoveCamPreviewDrag ja gravou X/Y nas variaveis.)
	if (g_ddCamPos.Current() != L"Personalizada") return;
	RECT rc; if (!GetWindowRect(g_camPreviewWnd, &rc)) return;
	g_camCustomX = rc.left;
	g_camCustomY = rc.top;
}

static void SaveMainWindowPlacement() {
	if (!g_main) return;
	if (IsIconic(g_main)) return; // minimizada: mantem a ultima posicao normal salva
	WINDOWPLACEMENT wp = { sizeof(wp) };
	if (GetWindowPlacement(g_main, &wp)) {
		g_winMaximized = (wp.showCmd == SW_SHOWMAXIMIZED);
		const RECT& rc = wp.rcNormalPosition;
		if (rc.right - rc.left > 0 && rc.bottom - rc.top > 0) {
			g_winX = rc.left;
			g_winY = rc.top;
			g_winW = rc.right - rc.left;
			g_winH = rc.bottom - rc.top;
		}
	}
}

static bool SaveSettings() {
	std::wstring path = SettingsPathW();
	if (path.empty()) return false;
	SaveCamCustomPos();
	SaveMainWindowPlacement();

	// Escreve todas as configuracoes neste arquivo. Chamado para o caminho
	// estavel (AppData) e tambem espelhado no .ini ao lado do .exe.
	auto writeAll = [&](const std::wstring& p) {
		IniSetInt(p, L"UiScalePercent", (int)std::round(g_uiScale * 100.0f));
		IniSetStr(p, L"Language", g_langBr ? L"pt-BR" : L"en");
		IniSetInt(p, L"MicGainPercent", g_micGainPercent);
		IniSetInt(p, L"CamCustomX", g_camCustomX);
		IniSetInt(p, L"CamCustomY", g_camCustomY);
		IniSetInt(p, L"CamPreviewW", g_camPreviewW);
		IniSetInt(p, L"CamPreviewH", g_camPreviewH);

		IniSetInt(p, L"FormatIdx", g_ddFormat.selected);
		IniSetInt(p, L"FpsIdx", g_ddFps.selected);
		IniSetInt(p, L"ResIdx", g_ddRes.selected);
		IniSetInt(p, L"CamPosIdx", g_ddCamPos.selected);
		IniSetInt(p, L"CamSizeIdx", g_ddCamSize.selected);
		IniSetInt(p, L"WebcamEnabled", g_webcamEnabled ? 1 : 0);
		IniSetInt(p, L"MicEnabled", g_micEnabled ? 1 : 0);
		IniSetInt(p, L"MonitorMic", g_monitorMic ? 1 : 0);
		IniSetInt(p, L"ActiveTabIdx", g_activeTab == Tab::Devices ? 1 : 0);

		IniSetInt(p, L"WinX", g_winX);
		IniSetInt(p, L"WinY", g_winY);
		IniSetInt(p, L"WinW", g_winW);
		IniSetInt(p, L"WinH", g_winH);
		IniSetInt(p, L"WinMaximized", g_winMaximized ? 1 : 0);

		IniSetInt(p, L"HkStartMods", (int)g_hkStart.mods);
		IniSetInt(p, L"HkStartVk", (int)g_hkStart.vk);
		IniSetInt(p, L"HkPauseMods", (int)g_hkPause.mods);
		IniSetInt(p, L"HkPauseVk", (int)g_hkPause.vk);
		IniSetInt(p, L"HkStopMods", (int)g_hkStop.mods);
		IniSetInt(p, L"HkStopVk", (int)g_hkStop.vk);

		// So sobrescreve o dispositivo salvo se houver um dispositivo real
		// selecionado. Sem dispositivo plugado o dropdown mostra o texto
		// "nenhum encontrado" e o nome bom salvo nao pode ser perdido.
		if (!IsMicPlaceholderW(g_ddMic.Current())) IniSetStr(p, L"MicDevice", g_ddMic.Current());
		if (!IsWebcamPlaceholderW(g_ddWebcam.Current())) IniSetStr(p, L"WebcamDevice", g_ddWebcam.Current());
		if (g_saveFolder) IniSetStr(p, L"SaveFolder", TrimW(GetTextW(g_saveFolder)));
	};

	writeAll(path);
	std::wstring legacy = UiScaleConfigPathW();
	if (!legacy.empty() && legacy != path) writeAll(legacy);
	return true;
}
// ---------------------------------------------------------------------------
// FFmpeg embutido
// O executavel carrega uma copia completa do FFmpeg como recurso (como o OBS
// faz com as DLLs dele). Na primeira execucao essa copia e gravada em
// %LOCALAPPDATA%\Leaf\ffmpeg.exe, entao o app funciona sozinho, sem
// precisar de um ffmpeg.exe instalado no PC.
// ---------------------------------------------------------------------------
static std::wstring ExtractBundledFfmpegW() {
	HRSRC res = FindResourceW(nullptr, MAKEINTRESOURCEW(IDR_FFMPEG), RT_RCDATA);
	if (!res) return L"";
	DWORD size = SizeofResource(nullptr, res);
	HGLOBAL data = LoadResource(nullptr, res);
	const void* bytes = data ? LockResource(data) : nullptr;
	if (!bytes || size < 1024) return L"";

	std::wstring dir = AppDataFolderW();
	if (dir.empty()) return L"";
	CreateDirectoryW(dir.c_str(), nullptr);
	EnsurePrivateFolderAclW(dir);

	std::wstring target = dir + L"\\ffmpeg.exe";
	std::wstring ini = dir + L"\\ffmpeg.ini";

	wchar_t bundle[128] = {};
	GetPrivateProfileStringW(L"Leaf", L"FfmpegBundle", L"", bundle, 128, ini.c_str());

	auto upToDate = [&]() {
		if (wcscmp(bundle, LEAF_FFMPEG_BUNDLE) != 0) return false;
		WIN32_FILE_ATTRIBUTE_DATA fad = {};
		if (!GetFileAttributesExW(target.c_str(), GetFileExInfoStandard, &fad)) return false;
		return fad.nFileSizeHigh == 0 && fad.nFileSizeLow == size;
	};
	if (upToDate()) return target;

	// Duas threads do app podem pedir o ffmpeg ao mesmo tempo (aquecimento e
	// inicio da gravacao), entao a extracao e serializada por um mutex nomeado.
	HANDLE lock = CreateMutexW(nullptr, FALSE, L"Local\\LeafFfmpegExtract");
	if (lock) WaitForSingleObject(lock, 20000);
	std::wstring result;
	if (upToDate()) {
		result = target;
	} else {
		// Grava em .tmp e renomeia, para nunca deixar uma copia pela metade.
		std::wstring temp = target + L".tmp";
		HANDLE out = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (out != INVALID_HANDLE_VALUE) {
			DWORD written = 0;
			BOOL ok = WriteFile(out, bytes, size, &written, nullptr);
			CloseHandle(out);
			if (ok && written == size && MoveFileExW(temp.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING)) {
				WritePrivateProfileStringW(L"Leaf", L"FfmpegBundle", LEAF_FFMPEG_BUNDLE, ini.c_str());
				result = target;
			} else {
				DeleteFileW(temp.c_str());
			}
		}
		// Se a troca falhou (por exemplo, um ffmpeg em execucao segurando o
		// arquivo), aproveita a copa que ja existe.
		if (result.empty() && GetFileAttributesW(target.c_str()) != INVALID_FILE_ATTRIBUTES) result = target;
	}
	if (lock) { ReleaseMutex(lock); CloseHandle(lock); }
	return result;
}

static std::wstring GetFfmpegPathW() {
	// 1) FFmpeg embutido (extraido do proprio executavel).
	std::wstring bundled = ExtractBundledFfmpegW();
	if (!bundled.empty()) return bundled;

	// 2) Um ffmpeg.exe ao lado do app, se alguem preferir trocar a versao.
	wchar_t appPath[MAX_PATH] = {};
	GetModuleFileNameW(nullptr, appPath, MAX_PATH);
	std::wstring dir(appPath);
	size_t slash = dir.find_last_of(L"\\/");
	if (slash != std::wstring::npos) dir.resize(slash);
	std::wstring local = dir + L"\\ffmpeg.exe";
	if (GetFileAttributesW(local.c_str()) != INVALID_FILE_ATTRIBUTES) return local;

	// 3) Somente caminhos absolutos conhecidos. NAO buscamos no PATH nem na
	// pasta atual (SearchPath): isso permitiria que um ffmpeg.exe plantado
	// por terceiros fosse executado no lugar do embutido.
	const wchar_t* knownPaths[] = {
		L"C:\\ffmpeg\\bin\\ffmpeg.exe",
		L"C:\\Program Files\\ffmpeg\\bin\\ffmpeg.exe"
	};
	for (const wchar_t* candidate : knownPaths) {
		if (GetFileAttributesW(candidate) != INVALID_FILE_ATTRIBUTES) return candidate;
	}
	return L"";
}

static std::wstring QuoteArgW(const std::wstring& s) {
	// Aspas no padrao do Windows (CommandLineToArgvW): escapa aspas internas
	// e barras antes de aspas/fim, para que nenhum caminho ou nome de
	// dispositivo consiga "quebrar" para fora do argumento na linha de
	// comando do FFmpeg.
	std::wstring r = L"\"";
	size_t backslashes = 0;
	for (wchar_t c : s) {
		if (c == L'\\') { ++backslashes; r += c; }
		else if (c == L'"') { r.append(backslashes + 1, L'\\'); r += L'"'; backslashes = 0; }
		else { backslashes = 0; r += c; }
	}
	r.append(backslashes, L'\\');
	r += L'"';
	return r;
}

static HRESULT GetDefaultRenderSampleRate(UINT& sampleRate) {
	sampleRate = 0;
	IMMDeviceEnumerator* enumerator = nullptr;
	IMMDevice* device = nullptr;
	IAudioClient* audioClient = nullptr;
	WAVEFORMATEX* mixFormat = nullptr;
	HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
		__uuidof(IMMDeviceEnumerator), (void**)&enumerator);
	if (SUCCEEDED(hr)) hr = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);
	if (SUCCEEDED(hr)) hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&audioClient);
	if (SUCCEEDED(hr)) hr = audioClient->GetMixFormat(&mixFormat);
	if (SUCCEEDED(hr) && mixFormat && mixFormat->nSamplesPerSec > 0) sampleRate = mixFormat->nSamplesPerSec;
	else if (SUCCEEDED(hr)) hr = E_FAIL;
	if (mixFormat) CoTaskMemFree(mixFormat);
	if (audioClient) audioClient->Release();
	if (device) device->Release();
	if (enumerator) enumerator->Release();
	return hr;
}

static float ReadWasapiSample(const BYTE* sample, WORD bitsPerSample, bool isFloat);

static std::wstring ToLowerW(std::wstring s) {
	for (auto& c : s) c = (wchar_t)towlower(c);
	return s;
}

static IMMDevice* FindCaptureDeviceByName(const std::wstring& name) {
	IMMDeviceEnumerator* enumerator = nullptr;
	IMMDeviceCollection* collection = nullptr;
	IMMDevice* selected = nullptr;
	IMMDevice* partial = nullptr;
	HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
		__uuidof(IMMDeviceEnumerator), (void**)&enumerator);
	if (SUCCEEDED(hr)) hr = enumerator->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &collection);
	if (SUCCEEDED(hr) && collection) {
		UINT count = 0;
		collection->GetCount(&count);
		std::wstring needle = ToLowerW(name);
		for (UINT i = 0; i < count && !selected; ++i) {
			IMMDevice* device = nullptr;
			if (FAILED(collection->Item(i, &device)) || !device) continue;
			IPropertyStore* props = nullptr;
			if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &props)) && props) {
				PROPVARIANT varName;
				PropVariantInit(&varName);
				if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &varName)) && varName.vt == VT_BSTR && varName.pwszVal) {
					std::wstring candidate = varName.pwszVal;
					if (_wcsicmp(candidate.c_str(), name.c_str()) == 0) {
						selected = device;
						device = nullptr;
					} else if (!partial) {
						std::wstring lc = ToLowerW(candidate);
						if (lc == needle || (!needle.empty() && (lc.find(needle) != std::wstring::npos || needle.find(lc) != std::wstring::npos))) {
							partial = device;
							device = nullptr;
						}
					}
				}
				PropVariantClear(&varName);
				props->Release();
			}
			if (device) device->Release();
		}
	}
	if (!selected) { selected = partial; partial = nullptr; }
	if (partial) partial->Release();
	if (collection) collection->Release();
	if (enumerator) enumerator->Release();
	return selected;
}

struct MicMonitorParams {
	std::wstring deviceName;
	HANDLE stopEvent = nullptr;
};

static void StopMicMonitor() {
	if (g_micMonitorStopEvent) SetEvent(g_micMonitorStopEvent);
	if (g_micMonitorThread) {
		WaitForSingleObject(g_micMonitorThread, 3000);
		CloseHandle(g_micMonitorThread);
		g_micMonitorThread = nullptr;
	}
	if (g_micMonitorStopEvent) {
		CloseHandle(g_micMonitorStopEvent);
		g_micMonitorStopEvent = nullptr;
	}
	g_micMonitorDevice.clear();
}

static DWORD WINAPI MicMonitorThread(LPVOID context) {
	MicMonitorParams* params = (MicMonitorParams*)context;
	HRESULT initHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	bool mustUninit = SUCCEEDED(initHr);
	HRESULT hr = (FAILED(initHr) && initHr != RPC_E_CHANGED_MODE) ? initHr : S_OK;

	IMMDevice* capDevice = nullptr;
	IMMDevice* renDevice = nullptr;
	IMMDeviceEnumerator* enumerator = nullptr;
	IAudioClient* capClient = nullptr;
	IAudioClient* renClient = nullptr;
	IAudioCaptureClient* capture = nullptr;
	IAudioRenderClient* render = nullptr;
	WAVEFORMATEX* capMix = nullptr;
	WAVEFORMATEX* renMix = nullptr;
	HANDLE capEvent = nullptr;
	std::wstring err;

	if (SUCCEEDED(hr)) hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
		__uuidof(IMMDeviceEnumerator), (void**)&enumerator);
	if (SUCCEEDED(hr)) {
		capDevice = FindCaptureDeviceByName(params->deviceName);
		if (!capDevice) hr = enumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &capDevice);
	}
	if (SUCCEEDED(hr)) hr = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &renDevice);
	if (SUCCEEDED(hr)) hr = capDevice->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&capClient);
	if (SUCCEEDED(hr)) hr = renDevice->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&renClient);
	if (SUCCEEDED(hr)) hr = capClient->GetMixFormat(&capMix);
	if (SUCCEEDED(hr)) hr = renClient->GetMixFormat(&renMix);

	// Capture using capture mix format (most compatible). Render using render mix format.
	if (SUCCEEDED(hr) && capMix && renMix) {
		hr = capClient->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 0, 0, capMix, nullptr);
		if (SUCCEEDED(hr)) {
			hr = renClient->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, 200000, 0, renMix, nullptr);
		}
	} else if (SUCCEEDED(hr)) {
		hr = E_FAIL;
	}

	if (SUCCEEDED(hr)) hr = capClient->GetService(__uuidof(IAudioCaptureClient), (void**)&capture);
	if (SUCCEEDED(hr)) hr = renClient->GetService(__uuidof(IAudioRenderClient), (void**)&render);

	capEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
	if (SUCCEEDED(hr) && !capEvent) hr = HRESULT_FROM_WIN32(GetLastError());
	if (SUCCEEDED(hr)) hr = capClient->SetEventHandle(capEvent);

	UINT32 renBufferFrames = 0;
	if (SUCCEEDED(hr)) hr = renClient->GetBufferSize(&renBufferFrames);

	auto parseFormat = [](WAVEFORMATEX* fmt, bool& isFloat, WORD& bits, UINT& channels, UINT& bytesPerSample) {
		isFloat = false; bits = 16; channels = 2; bytesPerSample = 2;
		if (!fmt) return;
		bits = fmt->wBitsPerSample;
		channels = fmt->nChannels ? fmt->nChannels : 2;
		bytesPerSample = (bits + 7) / 8;
		WORD tag = fmt->wFormatTag;
		if (tag == WAVE_FORMAT_IEEE_FLOAT) isFloat = true;
		else if (tag == WAVE_FORMAT_EXTENSIBLE && fmt->cbSize >= sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX)) {
			auto* ext = reinterpret_cast<WAVEFORMATEXTENSIBLE*>(fmt);
			isFloat = IsEqualGUID(ext->SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT);
		}
	};

	bool capIsFloat = false, renIsFloat = false;
	WORD capBits = 16, renBits = 16;
	UINT capCh = 2, renCh = 2;
	UINT capBps = 2, renBps = 2;
	parseFormat(capMix, capIsFloat, capBits, capCh, capBps);
	parseFormat(renMix, renIsFloat, renBits, renCh, renBps);
	UINT capRate = capMix ? capMix->nSamplesPerSec : 48000;
	UINT renRate = renMix ? renMix->nSamplesPerSec : 48000;

	if (SUCCEEDED(hr)) {
		hr = capClient->Start();
		if (SUCCEEDED(hr)) hr = renClient->Start();
	}

	double srcPos = 0.0;
	std::vector<float> capFloats; // interleaved capCh

	while (SUCCEEDED(hr)) {
		HANDLE waits[2] = { params->stopEvent, capEvent };
		DWORD wait = WaitForMultipleObjects(2, waits, FALSE, 100);
		if (wait == WAIT_OBJECT_0) break;
		if (wait != WAIT_OBJECT_0 + 1 && wait != WAIT_TIMEOUT) break;

		UINT32 packetFrames = 0;
		while (SUCCEEDED(capture->GetNextPacketSize(&packetFrames)) && packetFrames > 0) {
			BYTE* data = nullptr;
			UINT32 frames = 0;
			DWORD flags = 0;
			hr = capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
			if (FAILED(hr)) break;

			float gain = g_micGainPercent / 100.0f;
			// Convert capture frames to float (capCh)
			size_t base = capFloats.size();
			capFloats.resize(base + (size_t)frames * capCh);
			for (UINT32 f = 0; f < frames; ++f) {
				for (UINT ch = 0; ch < capCh; ++ch) {
					float v = 0.0f;
					if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT) && data) {
						const BYTE* s = data + (size_t)f * capMix->nBlockAlign + ch * capBps;
						v = ReadWasapiSample(s, capBits, capIsFloat) * gain;
					}
					capFloats[base + (size_t)f * capCh + ch] = std::clamp(v, -1.0f, 1.0f);
				}
			}
			capture->ReleaseBuffer(frames);
			packetFrames = 0;
		}

		// Write as much as fits into render buffer, resampling if needed.
		UINT32 padding = 0;
		if (FAILED(renClient->GetCurrentPadding(&padding))) padding = 0;
		UINT32 avail = (renBufferFrames > padding) ? (renBufferFrames - padding) : 0;
		UINT32 capFramesAvail = (UINT32)(capFloats.size() / (capCh ? capCh : 2));
		if (avail > 0 && capFramesAvail > 0) {
			// Determine how many output frames we can produce from available capture frames.
			UINT32 outFrames = avail;
			if (capRate == renRate) {
				if (outFrames > capFramesAvail) outFrames = capFramesAvail;
			} else {
				// max out frames limited by source
				UINT32 maxOut = (UINT32)((double)capFramesAvail * (double)renRate / (double)capRate);
				if (maxOut < 1) maxOut = 0;
				if (outFrames > maxOut) outFrames = maxOut;
			}
			if (outFrames > 0) {
				BYTE* out = nullptr;
				if (SUCCEEDED(render->GetBuffer(outFrames, &out)) && out) {
					for (UINT32 of = 0; of < outFrames; ++of) {
						// source frame index (linear)
						double src = (capRate == renRate) ? (double)of : ((double)of * (double)capRate / (double)renRate);
						UINT32 i0 = (UINT32)src;
						UINT32 i1 = (i0 + 1 < capFramesAvail) ? (i0 + 1) : i0;
						double t = src - (double)i0;
						for (UINT ch = 0; ch < renCh; ++ch) {
							UINT srcCh = (ch < capCh) ? ch : (capCh > 0 ? capCh - 1 : 0);
							float v0 = capFloats[(size_t)i0 * capCh + srcCh];
							float v1 = capFloats[(size_t)i1 * capCh + srcCh];
							float v = (float)((1.0 - t) * v0 + t * v1);
							v = std::clamp(v, -1.0f, 1.0f);
							BYTE* d = out + (size_t)of * renMix->nBlockAlign + ch * renBps;
							if (renIsFloat && renBits == 32) {
								memcpy(d, &v, sizeof(float));
							} else if (!renIsFloat && renBits == 16) {
								int16_t iv = (int16_t)std::lround(v * 32767.0f);
								memcpy(d, &iv, sizeof(iv));
							} else if (!renIsFloat && renBits == 32) {
								int32_t iv = (int32_t)std::lround((double)v * 2147483647.0);
								memcpy(d, &iv, sizeof(iv));
							} else if (!renIsFloat && renBits == 24) {
								int32_t iv = (int32_t)std::lround((double)v * 8388607.0);
								d[0] = (BYTE)(iv & 0xFF);
								d[1] = (BYTE)((iv >> 8) & 0xFF);
								d[2] = (BYTE)((iv >> 16) & 0xFF);
							} else {
								memset(d, 0, renBps);
							}
						}
					}
					render->ReleaseBuffer(outFrames, 0);
				}
				// Drop consumed capture frames
				UINT32 consumed = (capRate == renRate) ? outFrames : (UINT32)std::ceil((double)outFrames * (double)capRate / (double)renRate);
				if (consumed > capFramesAvail) consumed = capFramesAvail;
				capFloats.erase(capFloats.begin(), capFloats.begin() + (size_t)consumed * capCh);
				// Prevent unbounded growth if render can't keep up
				size_t maxKeep = (size_t)capRate * capCh; // 1 second max
				if (capFloats.size() > maxKeep) capFloats.erase(capFloats.begin(), capFloats.end() - maxKeep);
			}
		} else if (capFloats.size() > (size_t)capRate * capCh) {
			// drop old if we can't write
			capFloats.erase(capFloats.begin(), capFloats.end() - ((size_t)capRate / 2) * capCh);
		}
	}

	if (FAILED(hr) && g_main) {
		wchar_t buf[128];
		swprintf_s(buf, L"Monitor do microfone falhou (0x%08X)", (unsigned)hr);
		g_statusText = buf;
		PostMessageW(g_main, WM_USER + 1, 0, 0);
	}

	if (capClient) capClient->Stop();
	if (renClient) renClient->Stop();
	if (capEvent) CloseHandle(capEvent);
	if (render) render->Release();
	if (capture) capture->Release();
	if (renClient) renClient->Release();
	if (capClient) capClient->Release();
	if (renMix) CoTaskMemFree(renMix);
	if (capMix) CoTaskMemFree(capMix);
	if (renDevice) renDevice->Release();
	if (capDevice) capDevice->Release();
	if (enumerator) enumerator->Release();
	if (mustUninit) CoUninitialize();
	delete params;
	return 0;
}
static void StartMicMonitor() {
	StopMicMonitor();
	if (!g_monitorMic) return;
	if (g_isRecording) return; // Avoid fighting ffmpeg over the capture device.
	if (g_ddMic.Current().empty() || g_ddMic.Current() == L"Nenhum microfone encontrado") return;
	MicMonitorParams* p = new MicMonitorParams();
	p->deviceName = g_ddMic.Current();
	p->stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	if (!p->stopEvent) { delete p; return; }
	g_micMonitorStopEvent = p->stopEvent;
	g_micMonitorDevice = p->deviceName;
	g_micMonitorThread = CreateThread(nullptr, 0, MicMonitorThread, p, 0, nullptr);
	if (!g_micMonitorThread) {
		CloseHandle(p->stopEvent);
		g_micMonitorStopEvent = nullptr;
		g_micMonitorDevice.clear();
		delete p;
	}
}

static void UpdateMicMonitor() {
	if (g_monitorMic && !g_isRecording) {
		std::wstring cur = g_ddMic.Current();
		if (!g_micMonitorThread || g_micMonitorDevice != cur) StartMicMonitor();
	} else {
		StopMicMonitor();
	}
}

static float ReadWasapiSample(const BYTE* sample, WORD bitsPerSample, bool isFloat) {
	if (isFloat && bitsPerSample == 32) {
		float value;
		memcpy(&value, sample, sizeof(value));
		return std::isfinite(value) ? std::clamp(value, -1.0f, 1.0f) : 0.0f;
	}
	if (isFloat && bitsPerSample == 64) {
		double value;
		memcpy(&value, sample, sizeof(value));
		return std::isfinite(value) ? (float)std::clamp(value, -1.0, 1.0) : 0.0f;
	}
	if (!isFloat && bitsPerSample == 16) {
		int16_t value;
		memcpy(&value, sample, sizeof(value));
		return value / 32768.0f;
	}
	if (!isFloat && bitsPerSample == 24) {
		int32_t value = (int32_t)sample[0] | ((int32_t)sample[1] << 8) | ((int32_t)sample[2] << 16);
		if (value & 0x800000) value |= (int32_t)0xFF000000;
		return value / 8388608.0f;
	}
	if (!isFloat && bitsPerSample == 32) {
		int32_t value;
		memcpy(&value, sample, sizeof(value));
		return (float)(value / 2147483648.0);
	}
	return 0.0f;
}

static bool WriteLoopbackPacket(HANDLE pipe, HANDLE stopEvent, const void* data, DWORD size) {
	OVERLAPPED overlapped = {};
	overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	if (!overlapped.hEvent) return false;
	DWORD written = 0;
	BOOL ok = WriteFile(pipe, data, size, nullptr, &overlapped);
	if (!ok) {
		DWORD error = GetLastError();
		if (error != ERROR_IO_PENDING) {
			CloseHandle(overlapped.hEvent);
			return false;
		}
		HANDLE waits[] = { stopEvent, overlapped.hEvent };
		DWORD wait = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
		if (wait != WAIT_OBJECT_0 + 1) {
			CancelIoEx(pipe, &overlapped);
			WaitForSingleObject(overlapped.hEvent, INFINITE);
			CloseHandle(overlapped.hEvent);
			return false;
		}
		ok = wait == WAIT_OBJECT_0 + 1 && GetOverlappedResult(pipe, &overlapped, &written, FALSE);
	} else {
		ok = GetOverlappedResult(pipe, &overlapped, &written, FALSE);
	}
	CloseHandle(overlapped.hEvent);
	return ok && written == size;
}

static DWORD WINAPI LoopbackCaptureThread(LPVOID context) {
	LoopbackCaptureParams* params = (LoopbackCaptureParams*)context;
	HRESULT initResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	bool mustUninitialize = SUCCEEDED(initResult);
	HRESULT hr = FAILED(initResult) && initResult != RPC_E_CHANGED_MODE ? initResult : S_OK;
	IMMDeviceEnumerator* enumerator = nullptr;
	IMMDevice* device = nullptr;
	IAudioClient* audioClient = nullptr;
	IAudioCaptureClient* captureClient = nullptr;
	WAVEFORMATEX* mixFormat = nullptr;
	HANDLE audioEvent = nullptr;
	std::vector<float> output;

	if (SUCCEEDED(hr)) hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
		__uuidof(IMMDeviceEnumerator), (void**)&enumerator);
	if (SUCCEEDED(hr)) hr = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);
	if (SUCCEEDED(hr)) hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&audioClient);
	if (SUCCEEDED(hr)) hr = audioClient->GetMixFormat(&mixFormat);
	if (SUCCEEDED(hr) && (!mixFormat || mixFormat->nSamplesPerSec != params->expectedSampleRate ||
		mixFormat->nChannels == 0 || mixFormat->nBlockAlign == 0)) hr = AUDCLNT_E_UNSUPPORTED_FORMAT;

	bool isFloat = false;
	if (SUCCEEDED(hr)) {
		WORD formatTag = mixFormat->wFormatTag;
		if (formatTag == WAVE_FORMAT_EXTENSIBLE && mixFormat->cbSize >= sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX)) {
			const WAVEFORMATEXTENSIBLE* extensible = (const WAVEFORMATEXTENSIBLE*)mixFormat;
			isFloat = IsEqualGUID(extensible->SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT);
			if (!isFloat && !IsEqualGUID(extensible->SubFormat, KSDATAFORMAT_SUBTYPE_PCM)) hr = AUDCLNT_E_UNSUPPORTED_FORMAT;
		} else if (formatTag == WAVE_FORMAT_IEEE_FLOAT) {
			isFloat = true;
		} else if (formatTag != WAVE_FORMAT_PCM) {
			hr = AUDCLNT_E_UNSUPPORTED_FORMAT;
		}
		if (SUCCEEDED(hr) && !((isFloat && (mixFormat->wBitsPerSample == 32 || mixFormat->wBitsPerSample == 64)) ||
			(!isFloat && (mixFormat->wBitsPerSample == 16 || mixFormat->wBitsPerSample == 24 || mixFormat->wBitsPerSample == 32)))) {
			hr = AUDCLNT_E_UNSUPPORTED_FORMAT;
		}
	}
	if (SUCCEEDED(hr)) {
		audioEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
		if (!audioEvent) hr = HRESULT_FROM_WIN32(GetLastError());
	}
	if (SUCCEEDED(hr)) hr = audioClient->Initialize(AUDCLNT_SHAREMODE_SHARED,
		AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 0, 0, mixFormat, nullptr);
	if (SUCCEEDED(hr)) hr = audioClient->SetEventHandle(audioEvent);
	if (SUCCEEDED(hr)) hr = audioClient->GetService(__uuidof(IAudioCaptureClient), (void**)&captureClient);
	if (SUCCEEDED(hr)) hr = audioClient->Start();

	params->startupResult = hr;
	SetEvent(params->startupEvent);
	if (SUCCEEDED(hr)) {
		// Referencia de tempo: o gdigrab marca os quadros pelo relogio do Windows
		// e a pausa suspende o FFmpeg. O video e reancorado por numero de quadro
		// (setpts no comando) e o audio NAO grava o tempo de pausa: o que o
		// loopback entregar durante a pausa e descartado. O silencio so e usado
		// para cobrir silencio real do sistema, nunca a pausa. Ao retomar, o
		// relogio e reancorado em framesWritten para video e audio continuarem
		// sincronizados e a pausa sumir da duracao final.
		const UINT sampleRate = params->expectedSampleRate;
		const UINT64 framesTolerance = sampleRate / 10; // 100 ms
		ULONGLONG startTick = GetTickCount64();
		UINT64 framesWritten = 0;
		UINT64 silenceAhead = 0;
		bool wasPaused = false;
		std::vector<float> silence;
		auto writeSamples = [&](const float* data, size_t frames) -> bool {
			if (frames == 0) return true;
			return WriteLoopbackPacket(params->pipe, params->stopEvent, data,
				(DWORD)(frames * 2 * sizeof(float)));
		};
		auto writeSilence = [&](size_t frames) -> bool {
			if (frames == 0) return true;
			silence.assign(frames * 2, 0.0f);
			if (!writeSamples(silence.data(), frames)) return false;
			framesWritten += frames;
			silenceAhead += frames;
			return true;
		};
		auto fillGap = [&]() -> bool {
			UINT64 expected = (GetTickCount64() - startTick) * sampleRate / 1000;
			if (expected <= framesWritten + framesTolerance) return true;
			UINT64 missing = expected - framesWritten;
			size_t cap = (size_t)sampleRate / 5; // no maximo 200 ms por vez
			if (missing > cap) missing = cap;
			return writeSilence((size_t)missing);
		};
		auto flushCapturedAudio = [&]() {
			UINT32 queued = 0;
			while (SUCCEEDED(captureClient->GetNextPacketSize(&queued)) && queued > 0) {
				BYTE* ignored = nullptr;
				UINT32 frames = 0;
				DWORD flags = 0;
				if (FAILED(captureClient->GetBuffer(&ignored, &frames, &flags, nullptr, nullptr))) break;
				captureClient->ReleaseBuffer(frames);
			}
		};
		while (WaitForSingleObject(params->stopEvent, 0) != WAIT_OBJECT_0) {
			// Pausa: o FFmpeg esta suspenso. Descartamos o audio capturado e
			// NAO escrevemos nada no pipe: o tempo parado nao entra no arquivo.
			if (g_isPaused) {
				flushCapturedAudio();
				wasPaused = true;
				WaitForSingleObject(params->stopEvent, 20);
				continue;
			}
			if (wasPaused) {
				// Descarta o resto do audio que ficou no buffer durante a pausa
				// e reancora o relogio no ponto em que paramos. Sem isso,
				// fillGap acharia que faltam os segundos da pausa e gravaria
				// silencio, esticando o audio em relacao ao video.
				flushCapturedAudio();
				startTick = GetTickCount64() - (framesWritten * 1000 / sampleRate);
				wasPaused = false;
			}
			DWORD wait = WaitForSingleObject(audioEvent, 50);
			if (wait != WAIT_OBJECT_0 && wait != WAIT_TIMEOUT) {
				hr = HRESULT_FROM_WIN32(wait == WAIT_FAILED ? GetLastError() : ERROR_INVALID_HANDLE);
				break;
			}
			UINT32 packetFrames = 0;
			while (true) {
				hr = captureClient->GetNextPacketSize(&packetFrames);
				if (FAILED(hr) || packetFrames == 0) break;
				BYTE* input = nullptr;
				UINT32 frames = 0;
				DWORD flags = 0;
				hr = captureClient->GetBuffer(&input, &frames, &flags, nullptr, nullptr);
				if (FAILED(hr)) break;
				// Se o loopback ficou parado por muito tempo, o silencio ja
				// gravado nao deve consumir o audio atual.
				if (silenceAhead > (UINT64)sampleRate / 5) silenceAhead = 0;
				size_t skip = (size_t)(std::min<UINT64>(silenceAhead, frames));
				silenceAhead -= skip;
				size_t usable = (size_t)frames - skip;
				output.resize(usable * 2);
				for (size_t frame = 0; frame < usable; ++frame) {
					float left = 0.0f, right = 0.0f;
					if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT)) {
						const BYTE* samples = input + (size_t)(frame + skip) * mixFormat->nBlockAlign;
						UINT channels = mixFormat->nChannels;
						UINT bytesPerSample = (mixFormat->wBitsPerSample + 7) / 8;
						left = ReadWasapiSample(samples, mixFormat->wBitsPerSample, isFloat);
						right = channels > 1 ? ReadWasapiSample(samples + bytesPerSample, mixFormat->wBitsPerSample, isFloat) : left;
						if (channels > 2) {
							for (UINT channel = 2; channel < channels; ++channel) {
								float extra = ReadWasapiSample(samples + channel * bytesPerSample, mixFormat->wBitsPerSample, isFloat) * 0.5f;
								left += extra;
								right += extra;
							}
							left = std::clamp(left, -1.0f, 1.0f);
							right = std::clamp(right, -1.0f, 1.0f);
						}
					}
					output[frame * 2] = left;
					output[frame * 2 + 1] = right;
				}
				HRESULT releaseResult = captureClient->ReleaseBuffer(frames);
				if (FAILED(releaseResult)) {
					hr = releaseResult;
					break;
				}
				if (!writeSamples(output.data(), usable)) {
					hr = HRESULT_FROM_WIN32(GetLastError());
					break;
				}
				framesWritten += usable;
			}
			if (FAILED(hr)) break;
			if (!fillGap()) {
				hr = HRESULT_FROM_WIN32(GetLastError());
				break;
			}
		}
		HRESULT stopResult = audioClient->Stop();
		if (SUCCEEDED(hr) && FAILED(stopResult)) hr = stopResult;
	}

	if (captureClient) captureClient->Release();
	if (audioClient) audioClient->Release();
	if (device) device->Release();
	if (enumerator) enumerator->Release();
	if (mixFormat) CoTaskMemFree(mixFormat);
	if (audioEvent) CloseHandle(audioEvent);
	if (params->pipe != INVALID_HANDLE_VALUE) {
		DisconnectNamedPipe(params->pipe);
		CloseHandle(params->pipe);
		params->pipe = INVALID_HANDLE_VALUE;
	}
	if (mustUninitialize) CoUninitialize();
	InterlockedExchange(&params->runtimeResult, (LONG)hr);
	return FAILED(hr) ? 1 : 0;
}

// Testa de verdade se um encoder consegue abrir neste PC. Alguns nomes
// aparecem na lista do FFmpeg mesmo sem GPU compatÃ­vel (ex.: h264_nvenc em
// uma mÃ¡quina AMD), entÃ£o sÃ³ o teste real confirma.
static bool RunFfmpegProbe(const std::wstring& ffmpeg, const std::wstring& args, DWORD timeoutMs = 7000) {
	std::wstring cmd = QuoteArgW(ffmpeg) + L" " + args;
	STARTUPINFOW si = {};
	si.cb = sizeof(si);
	si.dwFlags = STARTF_USESHOWWINDOW;
	si.wShowWindow = SW_HIDE;

	PROCESS_INFORMATION pi = {};
	if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
		return false;
	}
	CloseHandle(pi.hThread);
	DWORD wait = WaitForSingleObject(pi.hProcess, timeoutMs);
	DWORD code = 1;
	if (wait == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &code);
	else TerminateProcess(pi.hProcess, 1);
	CloseHandle(pi.hProcess);
	return wait == WAIT_OBJECT_0 && code == 0;
}

static bool EncoderWorks(const std::wstring& ffmpeg, const wchar_t* name) {
	std::wstring args = L"-hide_banner -loglevel error -f lavfi -i color=c=black:s=256x144:r=5 -frames:v 3 -c:v " +
		std::wstring(name) + L" -pix_fmt yuv420p -f null NUL";
	return RunFfmpegProbe(ffmpeg, args, 8000);
}

static std::wstring ChooseDshowVideoInputArgs(const std::wstring& ffmpeg, const std::wstring& deviceName) {
	// Probe common modes. This makes webcam capture work across different devices
	// (including virtual cams like DroidCam) without hardcoding one device.
	const wchar_t* candidates[] = {
		L"-rtbufsize 256M",
		L"-rtbufsize 256M -framerate 30",
		L"-rtbufsize 256M -framerate 30 -vcodec mjpeg",
		L"-rtbufsize 256M -video_size 1280x720 -framerate 30",
		L"-rtbufsize 256M -video_size 1280x720 -framerate 30 -vcodec mjpeg",
		L"-rtbufsize 256M -video_size 640x480 -framerate 30",
		L"-rtbufsize 256M -video_size 640x480 -framerate 30 -vcodec mjpeg",
		L"-rtbufsize 256M -video_size 1920x1080 -framerate 30",
	};
	for (const wchar_t* c : candidates) {
		std::wstring args = L"-hide_banner -loglevel error -f dshow " + std::wstring(c) +
			L" -i " + QuoteArgW(L"video=" + deviceName) + L" -frames:v 1 -f null -";
		if (RunFfmpegProbe(ffmpeg, args, 7000)) return c;
	}
	// No probe worked: return empty so caller can show a friendly error instead of failing mid-record.
	return L"";
}
static std::mutex g_capsMutex;

static void EnsureEncoderCaps(const std::wstring& ffmpeg) {
	std::lock_guard<std::mutex> lock(g_capsMutex);
	if (g_caps.checked || ffmpeg.empty()) return;

	SECURITY_ATTRIBUTES sa = { sizeof(sa), nullptr, TRUE };
	HANDLE rPipe = nullptr, wPipe = nullptr;
	if (!CreatePipe(&rPipe, &wPipe, &sa, 0)) return;
	SetHandleInformation(rPipe, HANDLE_FLAG_INHERIT, 0);

	STARTUPINFOW si = {};
	si.cb = sizeof(si);
	si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
	si.wShowWindow = SW_HIDE;
	si.hStdOutput = wPipe;
	si.hStdError = wPipe;

	std::wstring cmd = QuoteArgW(ffmpeg) + L" -hide_banner -encoders";
	PROCESS_INFORMATION pi = {};
	std::string out;
	if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
		CloseHandle(wPipe);
		wPipe = nullptr;
		char buf[4096];
		DWORD rd = 0;
		// Prazo total de leitura: nunca bloquear para sempre num pipe se o
		// processo filho travar (o que tambem segurava o fechamento do app).
		ULONGLONG deadline = GetTickCount64() + 10000;
		while (GetTickCount64() < deadline) {
			DWORD avail = 0;
			if (!PeekNamedPipe(rPipe, nullptr, 0, nullptr, &avail, nullptr)) break;
			if (avail == 0) {
				if (WaitForSingleObject(pi.hProcess, 50) == WAIT_OBJECT_0) break;
				continue;
			}
			DWORD want = (std::min)(avail, (DWORD)sizeof(buf));
			if (!ReadFile(rPipe, buf, want, &rd, nullptr) || rd == 0) break;
			out.append(buf, rd);
		}
		if (WaitForSingleObject(pi.hProcess, 3000) != WAIT_OBJECT_0) TerminateProcess(pi.hProcess, 1);
		CloseHandle(pi.hThread);
		CloseHandle(pi.hProcess);
	}
	if (wPipe) CloseHandle(wPipe);
	CloseHandle(rPipe);

	g_caps.hasLibx264 = (out.find("libx264") != std::string::npos);
	g_caps.hasOpenH264 = (out.find("libopenh264") != std::string::npos);
	g_caps.hasH264Mf = (out.find("h264_mf") != std::string::npos);
	g_caps.hasH264Amf = (out.find("h264_amf") != std::string::npos);
	g_caps.hasH264Nvenc = (out.find("h264_nvenc") != std::string::npos);
	g_caps.hasH264Qsv = (out.find("h264_qsv") != std::string::npos);
	g_caps.hasVp9 = (out.find("libvpx-vp9") != std::string::npos);
	g_caps.hasVp8 = (out.find("libvpx ") != std::string::npos);
	g_caps.hasOpus = (out.find("libopus") != std::string::npos);
	g_caps.hasAac = (out.find(" aac ") != std::string::npos);
	g_caps.hasVorbis = (out.find("libvorbis") != std::string::npos);

	// Prefere o encoder de hardware da GPU (AMD, NVIDIA ou Intel): ele usa
	// pouca CPU e evita as travadas/quadros repetidos da gravaÃ§Ã£o em software.
	struct Candidate { const wchar_t* name; bool present; };
	const Candidate hw[] = {
		{ L"h264_amf",   g_caps.hasH264Amf },
		{ L"h264_nvenc", g_caps.hasH264Nvenc },
		{ L"h264_qsv",   g_caps.hasH264Qsv },
	};
	for (const Candidate& c : hw) {
		if (c.present && EncoderWorks(ffmpeg, c.name)) {
			g_caps.realtimeEncoder = c.name;
			break;
		}
	}
	// Media Foundation sÃ³ entra se nÃ£o houver libx264 (software mais rÃ¡pido).
	if (g_caps.realtimeEncoder.empty() && g_caps.hasH264Mf && !g_caps.hasLibx264) {
		if (EncoderWorks(ffmpeg, L"h264_mf")) g_caps.realtimeEncoder = L"h264_mf";
	}

	g_caps.checked = true;
}

static DWORD WINAPI PrewarmThread(LPVOID) {
	std::wstring ff = GetFfmpegPathW();
	if (!ff.empty()) EnsureEncoderCaps(ff);
	return 0;
}

static std::wstring BuildH264VideoArgs(bool realtime) {
	// Hardware primeiro: gravar 1080p com encoder de GPU deixa a CPU livre,
	// que Ã© o que evita o vÃ­deo "travado" (quadros repetidos) na gravaÃ§Ã£o.
	if (g_caps.realtimeEncoder == L"h264_amf") {
		return L" -c:v h264_amf -quality speed -rc cbr -b:v 8M -maxrate 8M -bufsize 16M -pix_fmt yuv420p";
	}
	if (g_caps.realtimeEncoder == L"h264_nvenc") {
		return L" -c:v h264_nvenc -preset p1 -tune ll -rc cbr -b:v 8M -maxrate 8M -bufsize 16M -pix_fmt yuv420p";
	}
	if (g_caps.realtimeEncoder == L"h264_qsv") {
		return L" -c:v h264_qsv -preset veryfast -b:v 8M -maxrate 8M -bufsize 16M -pix_fmt nv12";
	}
	if (g_caps.realtimeEncoder == L"h264_mf") {
		return L" -c:v h264_mf -b:v 8M -pix_fmt yuv420p";
	}
	if (g_caps.hasLibx264) {
		return realtime
			? L" -c:v libx264 -preset ultrafast -tune zerolatency -crf 26 -pix_fmt yuv420p"
			: L" -c:v libx264 -preset ultrafast -crf 24 -pix_fmt yuv420p";
	}
	if (g_caps.hasOpenH264) return L" -c:v libopenh264 -b:v 8M -pix_fmt yuv420p";
	return L" -c:v mpeg4 -q:v 4 -pix_fmt yuv420p";
}

static std::vector<std::wstring> EnumerateDShowDevices(REFCLSID category) {
	std::vector<std::wstring> devices;
	ICreateDevEnum* devEnum = nullptr;
	if (FAILED(CoCreateInstance(CLSID_SystemDeviceEnum, nullptr, CLSCTX_INPROC_SERVER, IID_ICreateDevEnum, (void**)&devEnum))) {
		return devices;
	}
	IEnumMoniker* enumMoniker = nullptr;
	if (devEnum->CreateClassEnumerator(category, &enumMoniker, 0) == S_OK && enumMoniker) {
		IMoniker* moniker = nullptr;
		while (enumMoniker->Next(1, &moniker, nullptr) == S_OK) {
			IPropertyBag* propBag = nullptr;
			if (SUCCEEDED(moniker->BindToStorage(nullptr, nullptr, IID_IPropertyBag, (void**)&propBag))) {
				VARIANT varName;
				VariantInit(&varName);
				if (SUCCEEDED(propBag->Read(L"FriendlyName", &varName, nullptr)) && varName.vt == VT_BSTR && varName.bstrVal) {
					devices.emplace_back(varName.bstrVal);
				}
				VariantClear(&varName);
				propBag->Release();
			}
			moniker->Release();
		}
		enumMoniker->Release();
	}
	devEnum->Release();
	return devices;
}

static void RefreshDeviceLists() {
	// A selecao atual do usuario tem prioridade sobre o valor salvo na
	// abertura: sem isso, "Atualizar dispositivos" revertia a escolha.
	if (!IsWebcamPlaceholderW(g_ddWebcam.Current())) g_pendingSavedWebcam = g_ddWebcam.Current();
	if (!IsMicPlaceholderW(g_ddMic.Current())) g_pendingSavedMic = g_ddMic.Current();

	g_webcamDevices = EnumerateDShowDevices(CLSID_VideoInputDeviceCategory);
	g_micDevices = EnumerateDShowDevices(CLSID_AudioInputDeviceCategory);

	g_ddWebcam.options = g_webcamDevices.empty() ? std::vector<std::wstring>{ L"Nenhuma webcam encontrada" } : g_webcamDevices;
	g_ddWebcam.selected = 0;
	if (!g_pendingSavedWebcam.empty()) {
		int idx = FindOptionIndex(g_ddWebcam.options, g_pendingSavedWebcam);
		if (idx >= 0) g_ddWebcam.selected = idx;
	}
	if (!IsWebcamPlaceholderW(g_ddWebcam.Current())) g_pendingSavedWebcam = g_ddWebcam.Current();

	g_ddMic.options = g_micDevices.empty() ? std::vector<std::wstring>{ L"Nenhum microfone encontrado" } : g_micDevices;
	g_ddMic.selected = 0;
	if (!g_pendingSavedMic.empty()) {
		int idx = FindOptionIndex(g_ddMic.options, g_pendingSavedMic);
		if (idx >= 0) g_ddMic.selected = idx;
	}
	if (!IsMicPlaceholderW(g_ddMic.Current())) g_pendingSavedMic = g_ddMic.Current();
}

static std::wstring FormatHotkey(const HotkeyBinding& hk) {
	if (hk.vk == 0) return L"Nenhum";
	std::wstring s;
	if (hk.mods & MOD_CONTROL) s += L"Ctrl + ";
	if (hk.mods & MOD_ALT) s += L"Alt + ";
	if (hk.mods & MOD_SHIFT) s += L"Shift + ";

	UINT scan = MapVirtualKeyW(hk.vk, MAPVK_VK_TO_VSC);
	wchar_t keyName[64] = {};
	if (hk.vk >= VK_F1 && hk.vk <= VK_F24) {
		swprintf_s(keyName, L"F%u", hk.vk - VK_F1 + 1);
	} else if (GetKeyNameTextW((LONG)(scan << 16), keyName, 64) <= 0) {
		swprintf_s(keyName, L"0x%02X", hk.vk);
	}
	s += keyName;
	return s;
}

static void RegisterAllHotkeys() {
	if (!g_main) return;
	UnregisterHotKey(g_main, 1);
	UnregisterHotKey(g_main, 2);
	UnregisterHotKey(g_main, 3);
	if (g_hkStart.vk) RegisterHotKey(g_main, 1, g_hkStart.mods | MOD_NOREPEAT, g_hkStart.vk);
	if (g_hkPause.vk) RegisterHotKey(g_main, 2, g_hkPause.mods | MOD_NOREPEAT, g_hkPause.vk);
	if (g_hkStop.vk) RegisterHotKey(g_main, 3, g_hkStop.mods | MOD_NOREPEAT, g_hkStop.vk);
}

static void ShowTrayNotification(const std::wstring& title, const std::wstring& message) {
	if (!g_main) return;
	NOTIFYICONDATAW nid = {};
	nid.cbSize = sizeof(nid);
	nid.hWnd = g_main;
	nid.uID = 1;
	nid.hIcon = (HICON)LoadImageW(g_hInstance, MAKEINTRESOURCEW(IDI_APP_ICON),
		IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
	if (!nid.hIcon) nid.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
	wcsncpy_s(nid.szTip, L"Leaf", _TRUNCATE);

	if (!g_trayIconAdded) {
		nid.uFlags = NIF_ICON | NIF_TIP;
		Shell_NotifyIconW(NIM_ADD, &nid);
		g_trayIconAdded = true;
	}

	nid.uFlags = NIF_INFO;
	nid.dwInfoFlags = NIIF_INFO;
	wcsncpy_s(nid.szInfoTitle, title.c_str(), _TRUNCATE);
	wcsncpy_s(nid.szInfo, message.c_str(), _TRUNCATE);
	Shell_NotifyIconW(NIM_MODIFY, &nid);
}

static DWORD WINAPI RecordingThread(LPVOID lpParam) {
	RecordLaunchParams* params = (RecordLaunchParams*)lpParam;
	EnsureEncoderCaps(params->ffmpeg);

	SECURITY_ATTRIBUTES sa = { sizeof(sa), nullptr, TRUE };
	HANDLE readIn = nullptr, writeIn = nullptr;
	HANDLE readErr = nullptr, writeErr = nullptr;
	if (!CreatePipe(&readIn, &writeIn, &sa, 0) || !CreatePipe(&readErr, &writeErr, &sa, 0)) {
		if (readIn) CloseHandle(readIn);
		if (writeIn) CloseHandle(writeIn);
		if (readErr) CloseHandle(readErr);
		if (writeErr) CloseHandle(writeErr);
		delete params;
		g_isRecording = false;
		g_isStopping = false;
		g_statusText = Tr(L"Erro ao criar pipe da grava\u00E7\u00E3o");
		PostMessageW(g_main, WM_USER + 1, 0, 0);
		return 1;
	}
	SetHandleInformation(writeIn, HANDLE_FLAG_INHERIT, 0);
	SetHandleInformation(readErr, HANDLE_FLAG_INHERIT, 0);

	HANDLE loopbackPipe = CreateNamedPipeW(params->loopbackPipeName.c_str(),
		PIPE_ACCESS_OUTBOUND | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
		PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
		1, 1024 * 1024, 1024 * 1024, 0, nullptr);
	if (loopbackPipe == INVALID_HANDLE_VALUE) {
		DWORD error = GetLastError();
		CloseHandle(readIn);
		CloseHandle(writeIn);
		CloseHandle(readErr);
		CloseHandle(writeErr);
		delete params;
		g_isRecording = false;
		g_isStopping = false;
		g_statusText = Tr(L"N\u00E3o foi poss\u00EDvel preparar o \u00E1udio do sistema");
		MessageBoxW(g_main, (TW(L"N\u00E3o foi poss\u00EDvel criar o canal de \u00E1udio do sistema (erro ", L"Could not create the system audio channel (error ") + std::to_wstring(error) + L").").c_str(), L"Leaf", MB_OK | MB_ICONERROR);
		PostMessageW(g_main, WM_USER + 1, 0, 0);
		return 1;
	}

	STARTUPINFOW si = {};
	si.cb = sizeof(si);
	si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
	si.wShowWindow = SW_HIDE;
	si.hStdInput = readIn;
	si.hStdOutput = writeErr;
	si.hStdError = writeErr;
	PROCESS_INFORMATION pi = {};
	if (!CreateProcessW(nullptr, params->command.data(), nullptr, nullptr, TRUE,
		CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
		DWORD error = GetLastError();
		CloseHandle(loopbackPipe);
		CloseHandle(readIn);
		CloseHandle(writeIn);
		CloseHandle(readErr);
		CloseHandle(writeErr);
		delete params;
		g_isRecording = false;
		g_isStopping = false;
		g_statusText = Tr(L"Falha ao iniciar o FFmpeg");
		MessageBoxW(g_main, (TW(L"N\u00E3o foi poss\u00EDvel iniciar o FFmpeg (erro ", L"Could not start FFmpeg (error ") + std::to_wstring(error) + L").").c_str(), L"Leaf", MB_OK | MB_ICONERROR);
		PostMessageW(g_main, WM_USER + 1, 0, 0);
		return 1;
	}
	CloseHandle(readIn);
	CloseHandle(writeErr);
	CloseHandle(pi.hThread);
	g_ffmpegProcess = pi.hProcess;
	g_ffmpegInput = writeIn;
	g_ffmpegErrRead = readErr;

	OVERLAPPED connect = {};
	connect.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	bool connected = false;
	DWORD connectError = connect.hEvent ? ERROR_SUCCESS : GetLastError();
	if (connect.hEvent) {
		if (ConnectNamedPipe(loopbackPipe, &connect)) {
			connected = true;
		} else {
			connectError = GetLastError();
			if (connectError == ERROR_PIPE_CONNECTED) {
				connected = true;
			} else if (connectError == ERROR_IO_PENDING) {
				HANDLE waits[] = { connect.hEvent, g_ffmpegProcess };
				DWORD wait = WaitForMultipleObjects(2, waits, FALSE, 15000);
				if (wait == WAIT_OBJECT_0) {
					DWORD transferred = 0;
					connected = GetOverlappedResult(loopbackPipe, &connect, &transferred, FALSE) != FALSE;
					if (!connected) connectError = GetLastError();
				} else {
					connectError = wait == WAIT_TIMEOUT ? ERROR_TIMEOUT : ERROR_PROCESS_ABORTED;
					CancelIoEx(loopbackPipe, &connect);
					WaitForSingleObject(connect.hEvent, INFINITE);
				}
			}
		}
	}
	if (!connected) {
		if (connect.hEvent) CloseHandle(connect.hEvent);
		CloseHandle(loopbackPipe);
		if (WaitForSingleObject(g_ffmpegProcess, 0) != WAIT_OBJECT_0) TerminateProcess(g_ffmpegProcess, 1);
		WaitForSingleObject(g_ffmpegProcess, INFINITE);
		g_lastFfmpegError.clear();
		char errorBuffer[1024];
		DWORD bytesRead = 0;
		while (ReadFile(g_ffmpegErrRead, errorBuffer, sizeof(errorBuffer), &bytesRead, nullptr) && bytesRead > 0) {
			if (g_lastFfmpegError.size() < 4096) g_lastFfmpegError.append(errorBuffer, bytesRead);
		}
		CloseHandle(g_ffmpegErrRead);
		g_ffmpegErrRead = nullptr;
		if (g_ffmpegInput) { CloseHandle(g_ffmpegInput); g_ffmpegInput = nullptr; }
		if (g_ffmpegProcess) { CloseHandle(g_ffmpegProcess); g_ffmpegProcess = nullptr; }
		delete params;
		g_isRecording = false;
		g_isPaused = false;
		g_isStopping = false;
		g_statusText = Tr(L"Falha ao conectar a captura do \u00E1udio do sistema");
		std::wstring message = TW(L"N\u00E3o foi poss\u00EDvel conectar o \u00E1udio do sistema (erro ", L"Could not connect system audio (error ") + std::to_wstring(connectError) + L").";
		if (!g_lastFfmpegError.empty()) message += L"\n" + ToWide(g_lastFfmpegError);
		MessageBoxW(g_main, message.c_str(), L"Leaf", MB_OK | MB_ICONERROR);
		PostMessageW(g_main, WM_USER + 1, 0, 0);
		return 1;
	}
	if (connect.hEvent) CloseHandle(connect.hEvent);

	HANDLE stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	HANDLE startupEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	if (!stopEvent || !startupEvent) {
		DWORD error = GetLastError();
		if (stopEvent) CloseHandle(stopEvent);
		if (startupEvent) CloseHandle(startupEvent);
		DisconnectNamedPipe(loopbackPipe);
		CloseHandle(loopbackPipe);
		TerminateProcess(g_ffmpegProcess, 1);
		WaitForSingleObject(g_ffmpegProcess, INFINITE);
		CloseHandle(g_ffmpegProcess);
		g_ffmpegProcess = nullptr;
		if (g_ffmpegInput) { CloseHandle(g_ffmpegInput); g_ffmpegInput = nullptr; }
		CloseHandle(g_ffmpegErrRead);
		g_ffmpegErrRead = nullptr;
		delete params;
		g_isRecording = false;
		g_isStopping = false;
		g_statusText = Tr(L"Falha ao iniciar o \u00E1udio do sistema");
		MessageBoxW(g_main, (TW(L"N\u00E3o foi poss\u00EDvel iniciar os eventos de captura de \u00E1udio (erro ", L"Could not start audio capture events (error ") + std::to_wstring(error) + L").").c_str(), L"Leaf", MB_OK | MB_ICONERROR);
		PostMessageW(g_main, WM_USER + 1, 0, 0);
		return 1;
	}

	LoopbackCaptureParams* captureParams = new LoopbackCaptureParams{
		loopbackPipe, stopEvent, startupEvent, params->loopbackSampleRate, E_PENDING };
	HANDLE captureThread = CreateThread(nullptr, 0, LoopbackCaptureThread, captureParams, 0, nullptr);
	if (!captureThread) {
		DWORD error = GetLastError();
		delete captureParams;
		CloseHandle(stopEvent);
		CloseHandle(startupEvent);
		DisconnectNamedPipe(loopbackPipe);
		CloseHandle(loopbackPipe);
		TerminateProcess(g_ffmpegProcess, 1);
		WaitForSingleObject(g_ffmpegProcess, INFINITE);
		CloseHandle(g_ffmpegProcess);
		g_ffmpegProcess = nullptr;
		if (g_ffmpegInput) { CloseHandle(g_ffmpegInput); g_ffmpegInput = nullptr; }
		CloseHandle(g_ffmpegErrRead);
		g_ffmpegErrRead = nullptr;
		delete params;
		g_isRecording = false;
		g_isStopping = false;
		g_statusText = Tr(L"Falha ao iniciar a captura do \u00E1udio do sistema");
		MessageBoxW(g_main, (TW(L"N\u00E3o foi poss\u00EDvel iniciar a captura do \u00E1udio do sistema (erro ", L"Could not start system audio capture (error ") + std::to_wstring(error) + L").").c_str(), L"Leaf", MB_OK | MB_ICONERROR);
		PostMessageW(g_main, WM_USER + 1, 0, 0);
		return 1;
	}
	g_loopbackStopEvent = stopEvent;
	delete params;

	HANDLE startupWaits[] = { startupEvent, g_ffmpegProcess };
	DWORD startupWait = WaitForMultipleObjects(2, startupWaits, FALSE, 10000);
	if (startupWait != WAIT_OBJECT_0 || FAILED(captureParams->startupResult)) {
		HRESULT captureError = captureParams->startupResult;
		SetEvent(stopEvent);
		if (WaitForSingleObject(g_ffmpegProcess, 0) != WAIT_OBJECT_0) TerminateProcess(g_ffmpegProcess, 1);
		WaitForSingleObject(g_ffmpegProcess, INFINITE);
		WaitForSingleObject(captureThread, INFINITE);
		CloseHandle(captureThread);
		delete captureParams;
		CloseHandle(startupEvent);
		CloseHandle(stopEvent);
		g_loopbackStopEvent = nullptr;
		g_lastFfmpegError.clear();
		char errorBuffer[1024];
		DWORD bytesRead = 0;
		while (ReadFile(g_ffmpegErrRead, errorBuffer, sizeof(errorBuffer), &bytesRead, nullptr) && bytesRead > 0) {
			if (g_lastFfmpegError.size() < 4096) g_lastFfmpegError.append(errorBuffer, bytesRead);
		}
		CloseHandle(g_ffmpegErrRead);
		g_ffmpegErrRead = nullptr;
		if (g_ffmpegInput) { CloseHandle(g_ffmpegInput); g_ffmpegInput = nullptr; }
		if (g_ffmpegProcess) { CloseHandle(g_ffmpegProcess); g_ffmpegProcess = nullptr; }
		g_isRecording = false;
		g_isPaused = false;
		g_isStopping = false;
		g_statusText = Tr(L"N\u00E3o foi poss\u00EDvel iniciar o \u00E1udio do sistema");
		std::wstring message = startupWait == WAIT_OBJECT_0
			? TW(L"A captura de \u00E1udio do sistema n\u00E3o p\u00F4de ser iniciada (HRESULT ", L"System audio capture could not be started (HRESULT ") + std::to_wstring((unsigned long)captureError) + L")."
			: std::wstring(T(L"Tempo limite ao iniciar a captura de \u00E1udio do sistema.", L"Timed out while starting system audio capture."));
		if (!g_lastFfmpegError.empty()) message += L"\n" + ToWide(g_lastFfmpegError);
		MessageBoxW(g_main, message.c_str(), L"Leaf", MB_OK | MB_ICONERROR);
		PostMessageW(g_main, WM_USER + 1, 0, 0);
		return 1;
	}

	g_lastFfmpegError.clear();
	bool loopbackFailed = false;
	char buffer[1024];
	while (WaitForSingleObject(g_ffmpegProcess, 0) != WAIT_OBJECT_0) {
		if (!g_isStopping && WaitForSingleObject(captureThread, 0) == WAIT_OBJECT_0) {
			loopbackFailed = true;
			HRESULT captureError = (HRESULT)InterlockedCompareExchange(&captureParams->runtimeResult, 0, 0);
			g_lastFfmpegError = "A captura de audio do sistema foi interrompida (HRESULT " + std::to_string((unsigned long)captureError) + ").";
			TerminateProcess(g_ffmpegProcess, 1);
			break;
		}
		DWORD available = 0;
		if (PeekNamedPipe(g_ffmpegErrRead, nullptr, 0, nullptr, &available, nullptr) && available > 0) {
			DWORD bytesRead = 0;
			DWORD toRead = (std::min)(available, (DWORD)sizeof(buffer));
			if (ReadFile(g_ffmpegErrRead, buffer, toRead, &bytesRead, nullptr) && bytesRead > 0 && g_lastFfmpegError.size() < 4096) {
				g_lastFfmpegError.append(buffer, bytesRead);
			}
		}
		Sleep(20);
	}
	if (loopbackFailed) WaitForSingleObject(g_ffmpegProcess, INFINITE);
	DWORD pendingErrorBytes = 0;
	while (PeekNamedPipe(g_ffmpegErrRead, nullptr, 0, nullptr, &pendingErrorBytes, nullptr) && pendingErrorBytes > 0) {
		DWORD bytesRead = 0;
		DWORD toRead = (std::min)(pendingErrorBytes, (DWORD)sizeof(buffer));
		if (!ReadFile(g_ffmpegErrRead, buffer, toRead, &bytesRead, nullptr) || bytesRead == 0) break;
		if (g_lastFfmpegError.size() < 4096) g_lastFfmpegError.append(buffer, bytesRead);
	}
	SetEvent(stopEvent);
	WaitForSingleObject(captureThread, INFINITE);
	CloseHandle(captureThread);
	delete captureParams;
	CloseHandle(startupEvent);
	CloseHandle(stopEvent);
	g_loopbackStopEvent = nullptr;
	CloseHandle(g_ffmpegErrRead);
	g_ffmpegErrRead = nullptr;

	DWORD exitCode = 0;
	WaitForSingleObject(g_ffmpegProcess, INFINITE);
	GetExitCodeProcess(g_ffmpegProcess, &exitCode);
	if (g_ffmpegInput) { CloseHandle(g_ffmpegInput); g_ffmpegInput = nullptr; }
	if (g_ffmpegProcess) { CloseHandle(g_ffmpegProcess); g_ffmpegProcess = nullptr; }

	g_isRecording = false;
	g_isPaused = false;
	g_isStopping = false;
	if (exitCode == 0) {
		size_t slash = g_lastRecording.find_last_of(L"\\/");
		std::wstring fname = (slash != std::wstring::npos) ? g_lastRecording.substr(slash + 1) : g_lastRecording;
		g_statusText = TW(L"Salvo: ", L"Saved: ") + fname;
		PostMessageW(g_main, WM_USER + 2, 0, 0);
	} else {
		g_statusText = TW(L"Erro ao gravar (c\u00F3digo ", L"Recording error (code ") + std::to_wstring(exitCode) + L")";
		if (!g_lastFfmpegError.empty()) MessageBoxW(g_main, ToWide(std::string(TA("Falha na grava\u00E7\u00E3o:\n", "Recording failed:\n")) + g_lastFfmpegError).c_str(), L"Leaf", MB_OK | MB_ICONERROR);
	}
	PostMessageW(g_main, WM_USER + 1, 0, 0);
	return 0;
}

static void StopRecording() {
	if (!g_isRecording || g_isStopping) return;
	g_isStopping = true;
	g_statusText = Tr(L"Finalizando grava\u00E7\u00E3o...");
	PostMessageW(g_main, WM_USER + 1, 0, 0);

	if (g_ffmpegProcess && g_isPaused) {
		SetProcessSuspended(g_ffmpegProcess, false);
		g_isPaused = false;
	}
	if (g_ffmpegInput) {
		DWORD written = 0;
		WriteFile(g_ffmpegInput, "q\n", 2, &written, nullptr);
		// Sem FlushFileBuffers: ele bloqueia a interface quando o FFmpeg ainda
		// n\u00E3o est\u00E1 lendo o stdin, e o CloseHandle j\u00E1 envia o comando.
		CloseHandle(g_ffmpegInput);
		g_ffmpegInput = nullptr;
	}
	if (g_loopbackStopEvent) SetEvent(g_loopbackStopEvent);
}

static void TogglePauseRecording() {
	if (!g_isRecording || g_isStopping || !g_ffmpegProcess) return;
	g_isPaused = !g_isPaused;
	SetProcessSuspended(g_ffmpegProcess, g_isPaused);
	g_statusText = g_isPaused ? Tr(L"Grava\u00E7\u00E3o pausada") : Tr(L"Gravando...");
	PostMessageW(g_main, WM_USER + 1, 0, 0);
}

static void GetPresetCamPos(int& x, int& y, int w, int h);
static bool IsCamPosPersonalizada() {
	return g_ddCamPos.Current() == L"Personalizada";
}

static void StartRecording() {
	if (g_isRecording) {
		StopRecording();
		return;
	}

	std::wstring ffmpeg = GetFfmpegPathW();
	if (ffmpeg.empty()) {
		MessageBoxW(g_main, T(L"FFmpeg n\u00E3o encontrado. Instale o FFmpeg pelo winget ou coloque ffmpeg.exe na pasta do programa.", L"FFmpeg not found. Install FFmpeg via winget or place ffmpeg.exe in the program folder."), L"Leaf", MB_OK | MB_ICONWARNING);
		return;
	}
	EnsureEncoderCaps(ffmpeg);

	std::wstring folder = TrimW(GetTextW(g_saveFolder));
	if (folder.empty()) folder = VideosFolderW();
	// A gravacao e SOMENTE local: nada de URL ou caminho de rede (UNC) como saida.
	if (folder.rfind(L"\\\\", 0) == 0 || folder.find(L"://") != std::wstring::npos) {
		MessageBoxW(g_main, T(L"A pasta de grava\u00E7\u00E3o precisa ser uma pasta local deste PC.", L"The recording folder must be a local folder on this PC."), L"Leaf", MB_OK | MB_ICONWARNING);
		return;
	}
	CreateDirectoryW(folder.c_str(), nullptr);
	{
		DWORD attr = GetFileAttributesW(folder.c_str());
		if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
			MessageBoxW(g_main, T(L"N\u00E3o foi poss\u00EDvel usar a pasta de grava\u00E7\u00E3o escolhida.", L"Could not use the chosen recording folder."), L"Leaf", MB_OK | MB_ICONWARNING);
			return;
		}
	}

	std::wstring format = g_ddFormat.Current();
	std::wstring fps = g_ddFps.Current();
	std::wstring resolution = g_ddRes.Current();

	if (format == L"WEBM" && !g_caps.hasOpus && !g_caps.hasVorbis) {
		MessageBoxW(g_main, T(L"O FFmpeg n\u00E3o possui encoder de \u00E1udio Opus/Vorbis para WEBM.", L"FFmpeg has no Opus/Vorbis audio encoder for WEBM."), L"Leaf", MB_OK | MB_ICONWARNING);
		return;
	}
	if (format != L"WEBM" && !g_caps.hasAac) {
		MessageBoxW(g_main, T(L"O FFmpeg n\u00E3o possui encoder AAC para gravar o \u00E1udio.", L"FFmpeg has no AAC encoder for audio recording."), L"Leaf", MB_OK | MB_ICONWARNING);
		return;
	}

	UINT systemAudioSampleRate = 0;
	HRESULT loopbackAvailable = GetDefaultRenderSampleRate(systemAudioSampleRate);
	if (FAILED(loopbackAvailable) || systemAudioSampleRate == 0) {
		MessageBoxW(g_main, T(L"N\u00E3o foi poss\u00EDvel acessar o dispositivo de sa\u00EDda de \u00E1udio padr\u00E3o do Windows. Verifique a sa\u00EDda de som e tente novamente.", L"Could not access the Windows default audio output device. Check your sound output and try again."), L"Leaf", MB_OK | MB_ICONWARNING);
		return;
	}

	if (format == L"WEBM" && !g_caps.hasVp9 && !g_caps.hasVp8) {
		MessageBoxW(g_main, T(L"O FFmpeg instalado neste PC n\u00E3o possui encoder VP8/VP9 para WEBM. Selecione MP4 ou MKV.", L"The FFmpeg installed on this PC has no VP8/VP9 encoder for WEBM. Select MP4 or MKV."), L"Leaf", MB_OK | MB_ICONWARNING);
		return;
	}

	if (format == L"WEBM") {
		if (!g_caps.hasOpus && !g_caps.hasVorbis) {
			MessageBoxW(g_main, T(L"O FFmpeg instalado neste PC n\u00E3o possui um encoder de \u00E1udio compat\u00EDvel com WEBM (Opus ou Vorbis). Selecione MP4 ou MKV.", L"The FFmpeg installed on this PC has no WEBM-compatible audio encoder (Opus or Vorbis). Select MP4 or MKV."), L"Leaf", MB_OK | MB_ICONWARNING);
			return;
		}
	} else {
		if (!g_caps.hasAac) {
			MessageBoxW(g_main, T(L"O FFmpeg instalado neste PC n\u00E3o possui suporte para o encoder de \u00E1udio AAC. Selecione WEBM ou MKV.", L"The FFmpeg installed on this PC does not support the AAC audio encoder. Select WEBM or MKV."), L"Leaf", MB_OK | MB_ICONWARNING);
			return;
		}
	}

	wchar_t name[128];
	SYSTEMTIME st;
	GetLocalTime(&st);
	swprintf_s(name, L"Leaf_%04d-%02d-%02d_%02d-%02d-%02d.%s",
		st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
		format == L"MKV" ? L"mkv" : format == L"WEBM" ? L"webm" : L"mp4");
	g_lastRecording = folder + L"\\" + name;

	bool useWebcam = g_webcamEnabled && !g_webcamDevices.empty();
	bool useMic = g_micEnabled && !g_micDevices.empty();
	if (useMic && (g_ddMic.Current().empty() || g_ddMic.Current() == L"Nenhum microfone encontrado")) useMic = false;
	if (useWebcam && (g_ddWebcam.Current().empty() || g_ddWebcam.Current() == L"Nenhuma webcam encontrada")) useWebcam = false;

	std::wstring webcamName = useWebcam ? g_ddWebcam.Current() : L"";
	std::wstring micName = useMic ? g_ddMic.Current() : L"";
	bool customCamPos = useWebcam && IsCamPosPersonalizada();
	bool customCamLiveWindow = customCamPos && g_camPreviewWnd && IsWindow(g_camPreviewWnd) && !g_camPreviewUserHidden;
	std::wstring webcamInputArgs;
	// Custom position normally uses the live preview window on screen (gdigrab captures it),
	// which allows moving it during recording. If the user closed the preview, fall back to
	// direct dshow capture so the webcam is still recorded.
	if (useWebcam && !webcamName.empty() && !customCamLiveWindow) {
		webcamInputArgs = ChooseDshowVideoInputArgs(ffmpeg, webcamName);
		if (webcamInputArgs.empty()) {
			MessageBoxW(g_main, T(L"N\u00E3o foi poss\u00EDvel abrir a webcam selecionada. Verifique se ela n\u00E3o est\u00E1 sendo usada por outro app.", L"Could not open the selected webcam. Check that it is not in use by another app."), L"Leaf", MB_OK | MB_ICONWARNING);
			return;
		}
	}
	// Nome do pipe com GUID aleatorio: outro processo local nao consegue
	// adivinhar/pre-criar o nome para interceptar o audio do sistema.
	std::wstring loopbackPipeSuffix;
	{
		GUID pipeGuid = {};
		wchar_t guidBuf[64] = {};
		if (SUCCEEDED(CoCreateGuid(&pipeGuid)) && StringFromGUID2(pipeGuid, guidBuf, 64) > 0) {
			loopbackPipeSuffix = guidBuf;
		} else {
			loopbackPipeSuffix = std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
		}
	}
	std::wstring loopbackPipeName = L"\\\\.\\pipe\\LeafLoopback-" + loopbackPipeSuffix;

	std::wstring command = QuoteArgW(ffmpeg) + L" -hide_banner -loglevel error";

	// Os inputs DirectShow precisam vir antes do gdigrab para preservar o FPS.
	int nextInputIdx = 0;
	int webcamIdx = -1;
	int micIdx = -1;

	if (useMic && !micName.empty()) {
		micIdx = nextInputIdx++;
		command += L" -f dshow -use_wallclock_as_timestamps 1 -i " + QuoteArgW(L"audio=" + micName);
	}
	if (useWebcam && !webcamName.empty() && !customCamLiveWindow) {
		webcamIdx = nextInputIdx++;
		command += L" -f dshow " + webcamInputArgs + L" -i " + QuoteArgW(L"video=" + webcamName);
	}
	int desktopIdx = nextInputIdx++;
	command += L" -f gdigrab -framerate " + fps + L" -i desktop";
	int systemAudioIdx = nextInputIdx++;
	command += L" -f f32le -ar " + std::to_wstring(systemAudioSampleRate) +
		L" -ac 2 -analyzeduration 0 -probesize 65536 -i " + QuoteArgW(loopbackPipeName);

	std::wstring scaleExpr;
	if (resolution == L"1280 x 720") scaleExpr = L"scale=1280:720";
	else if (resolution == L"854 x 480") scaleExpr = L"scale=854:480";
	else if (resolution == L"1920 x 1080") scaleExpr = L"scale=1920:1080";

	// A pausa suspende o FFmpeg e o gdigrab continua marcando os quadros pelo
	// relogio do Windows. Sem reancorar o PTS pelo numero do quadro, o trecho
	// pausado entraria no arquivo como 10s de imagem congelada. Com setpts=N,
	// a pausa simplesmente nao existe na duracao final do video.
	std::wstring pauseSafePts = L"setpts=N/(" + fps + L"*TB)";

	std::wstring filterComplex;
	std::wstring videoMap;
	std::wstring audioMap;

	if (webcamIdx >= 0) {
		std::wstring camSize = g_ddCamSize.Current();
		int camW = 320;
		if (camSize.find(L"240") != std::wstring::npos) camW = 240;
		else if (camSize.find(L"420") != std::wstring::npos) camW = 420;

		std::wstring camPos = g_ddCamPos.Current();
		std::wstring overlayXY = L"W-w-24:H-h-24";
		if (camPos == L"Inferior esquerdo") overlayXY = L"24:H-h-24";
		else if (camPos == L"Superior direito") overlayXY = L"W-w-24:24";
		else if (camPos == L"Superior esquerdo") overlayXY = L"24:24";
		else if (camPos == L"Personalizada") {
			int ox = g_camCustomX;
			int oy = g_camCustomY;
			if (g_camPreviewWnd && IsWindow(g_camPreviewWnd)) {
				RECT wr{}; if (GetWindowRect(g_camPreviewWnd, &wr)) { ox = wr.left; oy = wr.top; }
			}
			if (ox <= -32000 || oy <= -32000) { GetPresetCamPos(ox, oy, g_camPreviewW + kCamPreviewPad * 2, g_camPreviewH + kCamPreviewPad * 2 + kCamHudH); }
			// overlay position is the video area inside the preview window (accounts for border/padding)
			ox += kCamPreviewPad;
			oy += kCamPreviewPad;
			overlayXY = std::to_wstring(ox) + L":" + std::to_wstring(oy);
		}

		std::wstring fc = L"[" + std::to_wstring(desktopIdx) + L":v]";
		fc += scaleExpr.empty() ? L"null" : scaleExpr;
		fc += L"[bg];[" + std::to_wstring(webcamIdx) + L":v]scale=" + std::to_wstring(camW) + L":-2,format=yuv420p,fps=" + fps + L",setsar=1[cam];";
		fc += L"[bg][cam]overlay=" + overlayXY + L"[v];[v]" + pauseSafePts + L"[vout]";
		filterComplex = fc;
		videoMap = L" -map \"[vout]\"";
	} else if (micIdx >= 0) {
		// Quando ha mix de audio via filter_complex, o video tambem precisa
		// entrar no filter_complex (nao pode misturar -vf com -filter_complex).
		std::wstring vChain = L"[" + std::to_wstring(desktopIdx) + L":v]";
		if (!scaleExpr.empty()) vChain += scaleExpr + L",";
		vChain += pauseSafePts + L"[vout]";
		filterComplex = vChain;
		videoMap = L" -map \"[vout]\"";
	} else {
		std::wstring videoFilter = pauseSafePts;
		if (!scaleExpr.empty()) videoFilter = scaleExpr + L"," + videoFilter;
		command += L" -vf " + videoFilter;
		videoMap = L" -map " + std::to_wstring(desktopIdx) + L":v";
	}

	// Taxa de quadros fixa na saida. O gdigrab entrega alguns quadros com
	// atraso e, sem isso, o MP4/MKV sai com quadros de duracao variavel, o
	// que parece "travado" em alguns players.
	if (format != L"WEBM") command += L" -fps_mode cfr -r " + fps;

	if (format == L"WEBM") {
		command += g_caps.hasVp9 ? L" -c:v libvpx-vp9 -b:v 2M -deadline realtime -cpu-used 8" : L" -c:v libvpx -b:v 2M -deadline realtime";
	} else if (format == L"MKV") {
		command += BuildH264VideoArgs(true);
	} else {
		command += BuildH264VideoArgs(true) + L" -movflags +faststart";
	}
	if (micIdx >= 0) {
		wchar_t gainBuf[32];
		swprintf_s(gainBuf, L"%.2f", g_micGainPercent / 100.0);
		std::wstring audioGraph = L"[" + std::to_wstring(micIdx) + L":a]volume=" + gainBuf + L"[mic];[" +
			std::to_wstring(systemAudioIdx) + L":a][mic]amix=inputs=2:duration=longest:dropout_transition=2[aout]";
		if (!filterComplex.empty()) filterComplex += L";";
		filterComplex += audioGraph;
		audioMap = L" -map \"[aout]\"";
	} else {
		audioMap = L" -map " + std::to_wstring(systemAudioIdx) + L":a";
	}

	if (!filterComplex.empty()) command += L" -filter_complex " + QuoteArgW(filterComplex);
	command += videoMap;
	command += audioMap;
	if (format == L"WEBM") command += g_caps.hasOpus ? L" -c:a libopus -b:a 128k" : L" -c:a libvorbis -q:a 4";
	else command += L" -c:a aac -b:a 192k";

	command += L" -y " + QuoteArgW(g_lastRecording);

	// Feedback imediato na interface antes de a gravacao iniciar na thread.
	g_isRecording = true;
	g_isPaused = false;
	g_isStopping = false;
		g_statusText = Tr(L"Gravando...");
	SetTextW(g_saveFolder, folder);
	UpdateMicMonitor(); // release capture device so ffmpeg can use it
	SendMessageW(g_main, WM_USER + 1, 0, 0);

	RecordLaunchParams* params = new RecordLaunchParams{ ffmpeg, command, loopbackPipeName, systemAudioSampleRate };
	CreateThread(nullptr, 0, RecordingThread, params, 0, nullptr);
}

static void UpdateEditFont() {
	int targetH = -(int)std::round(15.0f * g_effScale);
	if (g_editFont && g_lastEditFontH == targetH) return;
	HFONT newFont = CreateFontW(targetH, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
		OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
	HWND allEdits[] = { g_saveFolder };
	for (HWND h : allEdits) {
		if (h) SendMessageW(h, WM_SETFONT, (WPARAM)newFont, FALSE);
	}
	if (g_editFont) DeleteObject(g_editFont);
	g_editFont = newFont;
	g_lastEditFontH = targetH;
}

static void PlaceEdit(HWND h, float boxX, float boxY, float boxW, float boxH) {
	if (!h) return;
	g_editFrames.push_back({ h, Gdiplus::RectF(boxX, boxY, boxW, boxH) });
	int padX = (int)std::round(S(11.0f));
	int eh = (int)std::round(S(20.0f));
	int ey = (int)std::round(boxY + (boxH - eh) * 0.5f);
	MoveWindow(h, (int)std::round(boxX) + padX, ey, (int)std::round(boxW) - padX * 2, eh, FALSE);
	ShowWindow(h, SW_SHOW);
}


static void SyncEditVisibility();

static void StopCamPreviewGraph() {
	if (g_camControl) { g_camControl->Stop(); }
	if (g_camVideoWindow) { g_camVideoWindow->put_Visible(OAFALSE); g_camVideoWindow->put_Owner((OAHWND)0); g_camVideoWindow->Release(); g_camVideoWindow = nullptr; }
	if (g_camControl) { g_camControl->Release(); g_camControl = nullptr; }
	if (g_camSourceFilter) { g_camSourceFilter->Release(); g_camSourceFilter = nullptr; }
	if (g_camGraph) { g_camGraph->Release(); g_camGraph = nullptr; }
	g_camPreviewDevice.clear();
}

static void CloseCamPreviewWindow(bool userHidden = false) {
	SaveCamCustomPos();
	SaveSettings(); // persiste a ultima posicao da camera
	StopCamPreviewGraph();
	if (g_camHudWnd && IsWindow(g_camHudWnd)) { DestroyWindow(g_camHudWnd); g_camHudWnd = nullptr; }
	if (g_camPreviewWnd && IsWindow(g_camPreviewWnd)) DestroyWindow(g_camPreviewWnd);
	g_camPreviewWnd = nullptr;
	g_camPreviewDragging = false;
	if (userHidden) g_camPreviewUserHidden = true;
}

static RECT GetCamPreviewInnerRect(HWND hwnd) {
	RECT rc{}; GetClientRect(hwnd, &rc);
	rc.left += kCamPreviewPad; rc.top += kCamPreviewPad; rc.right -= kCamPreviewPad; rc.bottom -= kCamPreviewPad;
	if (rc.right < rc.left) rc.right = rc.left;
	if (rc.bottom < rc.top) rc.bottom = rc.top;
	return rc;
}
static RECT GetCamPreviewHudRect(HWND hwnd) {
	RECT rc = GetCamPreviewInnerRect(hwnd);
	rc.bottom = (std::min)(rc.bottom, rc.top + kCamHudH);
	return rc;
}
static RECT GetCamPreviewVideoRect(HWND hwnd) {
	// Video sits below the HUD strip so the close button is never covered by the DirectShow surface.
	RECT rc = GetCamPreviewInnerRect(hwnd);
	rc.top = (std::min)(rc.bottom, rc.top + kCamHudH);
	return rc;
}

static void LayoutCamPreviewVideo() {
	if (!g_camPreviewWnd) return;
	RECT vr = GetCamPreviewVideoRect(g_camPreviewWnd);
	if (g_camVideoWindow) g_camVideoWindow->SetWindowPosition(vr.left, vr.top, vr.right - vr.left, vr.bottom - vr.top);
	if (g_camHudWnd && IsWindow(g_camHudWnd)) {
		RECT hr = GetCamPreviewHudRect(g_camPreviewWnd);
		SetWindowPos(g_camHudWnd, HWND_TOP, hr.left, hr.top, hr.right - hr.left, hr.bottom - hr.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
		InvalidateRect(g_camHudWnd, nullptr, FALSE);
	}
}

static IBaseFilter* FindDshowVideoFilter(const std::wstring& deviceName) {
	ICreateDevEnum* devEnum = nullptr;
	if (FAILED(CoCreateInstance(CLSID_SystemDeviceEnum, nullptr, CLSCTX_INPROC_SERVER, IID_ICreateDevEnum, (void**)&devEnum))) return nullptr;
	IEnumMoniker* enumMon = nullptr;
	HRESULT hr = devEnum->CreateClassEnumerator(CLSID_VideoInputDeviceCategory, &enumMon, 0);
	IBaseFilter* result = nullptr;
	if (hr == S_OK && enumMon) {
		IMoniker* mon = nullptr;
		while (enumMon->Next(1, &mon, nullptr) == S_OK) {
			IPropertyBag* bag = nullptr;
			if (SUCCEEDED(mon->BindToStorage(nullptr, nullptr, IID_IPropertyBag, (void**)&bag))) {
				VARIANT var; VariantInit(&var);
				if (SUCCEEDED(bag->Read(L"FriendlyName", &var, nullptr)) && var.vt == VT_BSTR) {
					if (deviceName == var.bstrVal) {
						mon->BindToObject(nullptr, nullptr, IID_IBaseFilter, (void**)&result);
					}
				}
				VariantClear(&var);
				bag->Release();
			}
			mon->Release();
			if (result) break;
		}
		enumMon->Release();
	}
	devEnum->Release();
	return result;
}

static bool StartCamPreviewGraph(HWND hwnd, const std::wstring& deviceName) {
	StopCamPreviewGraph();
	IBaseFilter* src = FindDshowVideoFilter(deviceName);
	if (!src) return false;
	g_camSourceFilter = src;

	IGraphBuilder* graph = nullptr;
	ICaptureGraphBuilder2* builder = nullptr;
	IMediaControl* control = nullptr;
	IVideoWindow* vidWin = nullptr;
	HRESULT hr = CoCreateInstance(CLSID_FilterGraph, nullptr, CLSCTX_INPROC_SERVER, IID_IGraphBuilder, (void**)&graph);
	if (SUCCEEDED(hr)) hr = CoCreateInstance(CLSID_CaptureGraphBuilder2, nullptr, CLSCTX_INPROC_SERVER, IID_ICaptureGraphBuilder2, (void**)&builder);
	if (SUCCEEDED(hr)) hr = builder->SetFiltergraph(graph);
	if (SUCCEEDED(hr)) hr = graph->AddFilter(src, L"CamSource");
	if (SUCCEEDED(hr)) hr = builder->RenderStream(&PIN_CATEGORY_PREVIEW, &MEDIATYPE_Video, src, nullptr, nullptr);
	if (SUCCEEDED(hr)) hr = graph->QueryInterface(IID_IMediaControl, (void**)&control);
	if (SUCCEEDED(hr)) hr = graph->QueryInterface(IID_IVideoWindow, (void**)&vidWin);
	if (SUCCEEDED(hr)) {
		vidWin->put_Owner((OAHWND)hwnd);
		vidWin->put_MessageDrain((OAHWND)hwnd);
		vidWin->put_WindowStyle(WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN);
		RECT vr = GetCamPreviewVideoRect(hwnd);
		vidWin->SetWindowPosition(vr.left, vr.top, vr.right - vr.left, vr.bottom - vr.top);
		vidWin->put_Visible(OATRUE);
		hr = control->Run();
	}
	if (FAILED(hr)) {
		if (vidWin) vidWin->Release();
		if (control) control->Release();
		if (builder) builder->Release();
		if (graph) graph->Release();
		g_camSourceFilter->Release(); g_camSourceFilter = nullptr;
		return false;
	}
	g_camGraph = graph;
	g_camControl = control;
	g_camVideoWindow = vidWin;
	if (builder) builder->Release();
	g_camPreviewDevice = deviceName;
	return true;
}

static void StartCamPreviewDrag(HWND hWnd, POINT clientPt) {
	g_camPreviewDragging = true;
	SetCapture(hWnd);
	RECT wr; GetWindowRect(hWnd, &wr);
	POINT screenPt = clientPt; ClientToScreen(hWnd, &screenPt);
	g_camPreviewDragOffset.x = screenPt.x - wr.left;
	g_camPreviewDragOffset.y = screenPt.y - wr.top;
}

static void MoveCamPreviewDrag(HWND hWnd, POINT clientPt) {
	if (!g_camPreviewDragging || !(GetKeyState(VK_LBUTTON) & 0x8000)) return;
	POINT screenPt = clientPt; ClientToScreen(hWnd, &screenPt);
	int x = screenPt.x - g_camPreviewDragOffset.x;
	int y = screenPt.y - g_camPreviewDragOffset.y;
	SetWindowPos(hWnd, HWND_TOPMOST, x, y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
	g_camCustomX = x; g_camCustomY = y; // live while recording/custom positioning
	SaveCamCustomPos();
}

static void EndCamPreviewDrag() {
	if (!g_camPreviewDragging) return;
	g_camPreviewDragging = false;
	ReleaseCapture();
	SaveCamCustomPos();
	SaveSettings(); // persist last position so user doesn't lose it
}

static LRESULT CALLBACK CamHudWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
	switch (msg) {
	case WM_ERASEBKGND: return 1;
	case WM_PAINT: {
		PAINTSTRUCT ps; HDC hdc = BeginPaint(hWnd, &ps);
		RECT rc; GetClientRect(hWnd, &rc);
		HBRUSH hudBr = CreateSolidBrush(RGB(35, 35, 35));
		FillRect(hdc, &rc, hudBr);
		DeleteObject(hudBr);
		SetBkMode(hdc, TRANSPARENT);
		SetTextColor(hdc, RGB(245, 245, 245));
		HFONT f = CreateFontW(-14, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
		HFONT old = (HFONT)SelectObject(hdc, f);
		RECT textRc = rc; textRc.left += 8; textRc.right -= 28;
		DrawTextW(hdc, L"Webcam", -1, &textRc, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
		RECT closeRc = rc; closeRc.left = closeRc.right - 28;
		DrawTextW(hdc, L"X", -1, &closeRc, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
		SelectObject(hdc, old); DeleteObject(f);
		EndPaint(hWnd, &ps);
		return 0;
	}
	case WM_LBUTTONDOWN: {
		POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
		RECT rc; GetClientRect(hWnd, &rc);
		RECT closeRc = rc; closeRc.left = closeRc.right - 28;
		if (PtInRect(&closeRc, pt)) { CloseCamPreviewWindow(true); return 0; }
		POINT ptParent = pt; ClientToScreen(hWnd, &ptParent);
		HWND parent = GetParent(hWnd);
		ScreenToClient(parent, &ptParent);
		StartCamPreviewDrag(parent, ptParent);
		return 0;
	}
	case WM_MOUSEMOVE: {
		POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
		HWND parent = GetParent(hWnd);
		ClientToScreen(hWnd, &pt); ScreenToClient(parent, &pt);
		MoveCamPreviewDrag(parent, pt);
		return 0;
	}
	case WM_LBUTTONUP:
		EndCamPreviewDrag();
		return 0;
	case WM_SETCURSOR:
		SetCursor(LoadCursorW(nullptr, IDC_ARROW));
		return TRUE;
	}
	return DefWindowProcW(hWnd, msg, wParam, lParam);
}

static LRESULT CALLBACK CamPreviewWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
	switch (msg) {
	case WM_ERASEBKGND:
		return 1;
	case WM_PAINT: {
		PAINTSTRUCT ps; HDC hdc = BeginPaint(hWnd, &ps);
		RECT rc; GetClientRect(hWnd, &rc);
		HBRUSH border = CreateSolidBrush(RGB(130, 130, 130));
		FillRect(hdc, &rc, border);
		DeleteObject(border);
		RECT inner = GetCamPreviewInnerRect(hWnd);
		HBRUSH bg = CreateSolidBrush(RGB(0, 0, 0));
		FillRect(hdc, &inner, bg);
		DeleteObject(bg);
		EndPaint(hWnd, &ps);
		return 0;
	}
	case WM_SIZE:
		LayoutCamPreviewVideo();
		return 0;
	case WM_LBUTTONDOWN: {
		POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
		StartCamPreviewDrag(hWnd, pt);
		return 0;
	}
	case WM_MOUSEMOVE: {
		POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
		MoveCamPreviewDrag(hWnd, pt);
		return 0;
	}
	case WM_LBUTTONUP:
		EndCamPreviewDrag();
		return 0;
	case WM_NCHITTEST:
		return HTCLIENT;
	case WM_CLOSE:
		CloseCamPreviewWindow();
		return 0;
	}
	return DefWindowProcW(hWnd, msg, wParam, lParam);
}
static void EnsureCamPreviewClass() {
	static bool registered = false;
	if (registered) return;
	WNDCLASSEXW wc{};
	wc.cbSize = sizeof(wc);
	wc.lpfnWndProc = CamPreviewWndProc;
	wc.hInstance = g_hInstance;
	wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	wc.lpszClassName = kCamPreviewClass;
	RegisterClassExW(&wc);

	WNDCLASSEXW hc{};
	hc.cbSize = sizeof(hc);
	hc.lpfnWndProc = CamHudWndProc;
	hc.hInstance = g_hInstance;
	hc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	hc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
	hc.lpszClassName = L"LeafCamHudWnd";
	RegisterClassExW(&hc);
	registered = true;
}
static void GetPresetCamPos(int& x, int& y, int w, int h) {
	RECT wa{}; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
	std::wstring camPos = g_ddCamPos.Current();
	const int margin = 24;
	if (camPos == L"Inferior esquerdo") { x = wa.left + margin; y = wa.bottom - h - margin; }
	else if (camPos == L"Superior direito") { x = wa.right - w - margin; y = wa.top + margin; }
	else if (camPos == L"Superior esquerdo") { x = wa.left + margin; y = wa.top + margin; }
	else { x = wa.right - w - margin; y = wa.bottom - h - margin; } // Inferior direito default
}

static void PositionCamPreviewWindowForCurrentMode() {
	if (!g_camPreviewWnd) return;
	RECT rc{}; GetWindowRect(g_camPreviewWnd, &rc);
	int w = rc.right - rc.left; int h = rc.bottom - rc.top;
	if (w <= 0) w = g_camPreviewW + kCamPreviewPad * 2;
	if (h <= 0) h = g_camPreviewH + kCamPreviewPad * 2 + kCamHudH;
	int x = g_camCustomX, y = g_camCustomY;
	bool hasCustom = (x > -32000 && y > -32000);
	if (IsCamPosPersonalizada()) {
		if (!hasCustom) { GetPresetCamPos(x, y, w, h); g_camCustomX = x; g_camCustomY = y; }
	} else {
		GetPresetCamPos(x, y, w, h);
	}
	SetWindowPos(g_camPreviewWnd, HWND_TOPMOST, x, y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

static void ShowCamPreviewWindow(bool forceShow) {
	if (!g_webcamEnabled) { CloseCamPreviewWindow(false); return; }
	std::wstring device = g_ddWebcam.Current();
	if (device.empty() || device == L"Nenhuma webcam encontrada") return;
	if (g_camPreviewUserHidden && !forceShow) return;
	EnsureCamPreviewClass();

	std::wstring camSize = g_ddCamSize.Current();
	g_camPreviewW = 320;
	if (camSize.find(L"240") != std::wstring::npos) g_camPreviewW = 240;
	else if (camSize.find(L"420") != std::wstring::npos) g_camPreviewW = 420;
	g_camPreviewH = (int)std::round(g_camPreviewW * 0.75f);

	int w = g_camPreviewW + kCamPreviewPad * 2;
	int h = g_camPreviewH + kCamPreviewPad * 2 + kCamHudH;
	if (!g_camPreviewWnd) {
		g_camPreviewWnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kCamPreviewClass, L"Webcam Preview",
			WS_POPUP | WS_VISIBLE, 0, 0, w, h, g_main, nullptr, g_hInstance, nullptr);
		PositionCamPreviewWindowForCurrentMode();
	} else {
		SetWindowPos(g_camPreviewWnd, HWND_TOPMOST, 0, 0, w, h, SWP_NOMOVE | SWP_NOACTIVATE | (forceShow ? SWP_SHOWWINDOW : 0));
		if (forceShow) ShowWindow(g_camPreviewWnd, SW_SHOWNOACTIVATE);
		PositionCamPreviewWindowForCurrentMode();
	}

	// During recording: preset modes use ffmpeg dshow overlay, so hide preview window to avoid
	// covering desktop capture and camera device conflicts.
	// Custom mode keeps preview visible/movable and gdigrab captures it live.
	if (g_isRecording && !IsCamPosPersonalizada()) {
		StopCamPreviewGraph();
		if (g_camHudWnd) ShowWindow(g_camHudWnd, SW_HIDE);
		if (g_camPreviewWnd) ShowWindow(g_camPreviewWnd, SW_HIDE);
		return;
	}
	if (g_isRecording && IsCamPosPersonalizada()) {
		if (g_camPreviewWnd) ShowWindow(g_camPreviewWnd, SW_SHOWNOACTIVATE);
		if (g_camHudWnd) ShowWindow(g_camHudWnd, SW_SHOW);
	}

	if (g_camPreviewWnd && g_camPreviewDevice != device) {
		if (!StartCamPreviewGraph(g_camPreviewWnd, device)) {
			StopCamPreviewGraph();
		}
		LayoutCamPreviewVideo();
		InvalidateRect(g_camPreviewWnd, nullptr, FALSE);
	} else if (g_camPreviewWnd) {
		LayoutCamPreviewVideo();
	}

	// HUD overlay child (white X) on top of the video.
	if (g_camPreviewWnd) {
		RECT hr = GetCamPreviewHudRect(g_camPreviewWnd);
		if (!g_camHudWnd || !IsWindow(g_camHudWnd)) {
			g_camHudWnd = CreateWindowExW(0, L"LeafCamHudWnd", L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
				hr.left, hr.top, hr.right - hr.left, hr.bottom - hr.top, g_camPreviewWnd, nullptr, g_hInstance, nullptr);
		} else {
			SetWindowPos(g_camHudWnd, HWND_TOP, hr.left, hr.top, hr.right - hr.left, hr.bottom - hr.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
		}
		ShowWindow(g_camHudWnd, SW_SHOW);
		InvalidateRect(g_camHudWnd, nullptr, FALSE);
	}
}

static void UpdateCamPreviewForSelection(bool userInitiated = false) {
	if (g_webcamEnabled) {
		if (userInitiated) g_camPreviewUserHidden = false;
		ShowCamPreviewWindow(true);
	} else {
		g_camPreviewUserHidden = false;
		CloseCamPreviewWindow(false);
	}
}

static void LayoutUI(int cw, int ch) {
	g_buttons.clear();
	g_visibleDropdowns.clear();
	g_editFrames.clear();

	float fitH = (float)ch / 585.0f;
	float fitW = (float)cw / 960.0f;
	g_effScale = (std::min)({ g_uiScale, fitH, fitW });
	if (g_effScale < 0.65f) g_effScale = 0.65f;
	UpdateEditFont();

	float th = TitleH();
	float sw = SideW();

	// Titlebar controls
	float wbW = S(36.0f), wbH = S(28.0f), wbY = (th - wbH) * 0.5f;
	g_buttons.push_back({ ID_WIN_MIN, Gdiplus::RectF((float)cw - wbW * 3.0f - S(16.0f), wbY, wbW, wbH), L"", BtnKind::TitleMin });
	g_buttons.push_back({ ID_WIN_MAX, Gdiplus::RectF((float)cw - wbW * 2.0f - S(12.0f), wbY, wbW, wbH), L"", BtnKind::TitleMax });
	g_buttons.push_back({ ID_WIN_CLOSE, Gdiplus::RectF((float)cw - wbW - S(8.0f), wbY, wbW, wbH), L"", BtnKind::TitleClose });

	wchar_t scaleTxt[16];
	swprintf_s(scaleTxt, L"%d%%", (int)std::round(g_uiScale * 100.0f));
	float scX = (float)cw - wbW * 3.0f - S(148.0f);
	float scH = S(26.0f), scY = (th - scH) * 0.5f;
	g_buttons.push_back({ ID_SCALE_DOWN, Gdiplus::RectF(scX, scY, S(28.0f), scH), L"-", BtnKind::Scale });
	g_buttons.push_back({ ID_SCALE_RESET, Gdiplus::RectF(scX + S(30.0f), scY, S(54.0f), scH), scaleTxt, BtnKind::Scale });
	g_buttons.push_back({ ID_SCALE_UP, Gdiplus::RectF(scX + S(86.0f), scY, S(28.0f), scH), L"+", BtnKind::Scale });

	// Botao de idioma ao lado esquerdo do HUD de escala, com o mesmo design.
	// Mostra o idioma de destino: em ingles mostra "PT-BR" (clique vai para
	// portugues) e em portugues mostra "EN" (clique vai para ingles).
	g_buttons.push_back({ ID_LANG_TOGGLE, Gdiplus::RectF(scX - S(66.0f), scY, S(58.0f), scH),
		g_langBr ? L"EN" : L"PT-BR", BtnKind::Scale });

	// Sidebar navigation
	float navX = S(16.0f), navW = sw - S(32.0f), navH = S(46.0f);
	g_buttons.push_back({ ID_NAV_RECORD, Gdiplus::RectF(navX, S(198.0f), navW, navH), L"Gravador", BtnKind::Nav, g_activeTab == Tab::Record });
	g_buttons.push_back({ ID_NAV_DEVICES, Gdiplus::RectF(navX, S(254.0f), navW, navH), L"C\u00E2mera & Atalhos", BtnKind::Nav, g_activeTab == Tab::Devices });
	g_buttons.push_back({ ID_NAV_FOLDER, Gdiplus::RectF(navX, S(310.0f), navW, navH), L"Abrir pasta", BtnKind::Nav, false });

	float cx = sw + S(26.0f);
	float cardW = (float)cw - sw - S(52.0f);
	if (cardW < S(520.0f)) cardW = S(520.0f);

	HWND allEdits[] = { g_saveFolder };
	for (HWND h : allEdits) {
		if (h) ShowWindow(h, SW_HIDE);
	}

	float ddH = S(38.0f);

	if (g_activeTab == Tab::Record) {
		// Card 1 (topo): controles FORMATO e FPS (a UI que estava ao lado da resolucao subiu)
		float wFmt = S(220.0f);
		float wFps = S(170.0f);
		float xFmt = cx + S(22.0f);
		float xFps = xFmt + wFmt + S(18.0f);
		float ddTopY = S(104.0f);
		g_ddFormat.rect = Gdiplus::RectF(xFmt, ddTopY, wFmt, ddH);
		g_ddFps.rect = Gdiplus::RectF(xFps, ddTopY, wFps, ddH);

		// Card 2: Pasta de gravacao (sem rotulo: o campo ocupa a largura toda)
		float btnFolderW = S(166.0f);
		float editX = cx + S(22.0f);
		float editW = cardW - S(60.0f) - btnFolderW;
		PlaceEdit(g_saveFolder, editX, S(190.0f), editW, S(40.0f));
		g_buttons.push_back({ ID_CHOOSE_FOLDER, Gdiplus::RectF(cx + cardW - btnFolderW - S(22.0f), S(190.0f), btnFolderW, S(40.0f)), L"Escolher pasta", BtnKind::Outline });

		// Card 3: Configuracao Rapida com o menu de RESOLUCAO ao lado do botao de gravacao
		float ddResY = S(292.0f);
		float btnY = S(291.0f);
		float btnH = S(40.0f);
		// A RESOLUCAO fica sempre a esquerda do botao de gravacao. A largura
		// encolhe em janelas estreitas para nao sair do card.
		auto resWidthFor = [&](float leftOfRes) {
			float w = leftOfRes - S(18.0f) - S(22.0f);
			if (w > S(220.0f)) w = S(220.0f);
			if (w < S(140.0f)) w = S(140.0f);
			return w;
		};
		if (g_isRecording) {
			float pauseW = S(166.0f);
			float stopW = S(180.0f);
			float stopX = cx + cardW - stopW - S(22.0f);
			float pauseX = stopX - pauseW - S(12.0f);
			float resW = resWidthFor(pauseX - cx);
			float xRes = pauseX - resW - S(18.0f);
			g_ddRes.rect = Gdiplus::RectF(xRes, ddResY, resW, ddH);
			g_buttons.push_back({ ID_PAUSE_RECORD, Gdiplus::RectF(pauseX, btnY, pauseW, btnH),
				g_isPaused ? L"Retomar" : L"Pausar", BtnKind::Outline });
			g_buttons.push_back({ ID_START_RECORD, Gdiplus::RectF(stopX, btnY, stopW, btnH),
				g_isStopping ? L"Parando..." : L"Parar grava\u00E7\u00E3o", BtnKind::Primary });
		} else {
			float startW = S(166.0f);
			float startX = cx + cardW - startW - S(22.0f);
			float resW = resWidthFor(startX - cx);
			float xRes = startX - resW - S(18.0f);
			g_ddRes.rect = Gdiplus::RectF(xRes, ddResY, resW, ddH);
			g_buttons.push_back({ ID_START_RECORD, Gdiplus::RectF(startX, btnY, startW, btnH),
				L"Iniciar grava\u00E7\u00E3o", BtnKind::Primary });
		}
		g_visibleDropdowns = { &g_ddFormat, &g_ddFps, &g_ddRes };

		// Presets dentro do Card 3, em grade 2x2 com campos de clique
		// pequenos (A/C na primeira linha e B/D na segunda):
		//   A = 1080p/60 (sup. esq.)   C = 720p/30 (sup. dir.)
		//   B = 1080p/30 (inf. esq.)   D = 480p/15 (inf. dir.)
		float pGap = S(12.0f);
		float pRowGap = S(8.0f);
		float pW = (cardW - S(44.0f) - pGap) * 0.5f;
		if (pW > S(210.0f)) pW = S(210.0f);
		// Grade encostada no canto esquerdo do card, mantendo a ordem A/B
		// na coluna esquerda e C/D na coluna direita.
		float pX = cx + S(22.0f);
		float pY = S(339.0f);
		float pH = S(36.0f);
		float pY2 = pY + pH + pRowGap;
		g_buttons.push_back({ ID_PRESET_1080_60, Gdiplus::RectF(pX, pY, pW, pH), L"1080p / 60 FPS", BtnKind::Preset, g_ddRes.selected == 1 && g_ddFps.selected == 3 });
		g_buttons.push_back({ ID_PRESET_1080_30, Gdiplus::RectF(pX, pY2, pW, pH), L"1080p / 30 FPS", BtnKind::Preset, g_ddRes.selected == 1 && g_ddFps.selected == 2 });
		g_buttons.push_back({ ID_PRESET_720, Gdiplus::RectF(pX + pW + pGap, pY, pW, pH), L"720p / 30 FPS", BtnKind::Preset, g_ddRes.selected == 2 && g_ddFps.selected == 2 });
		g_buttons.push_back({ ID_PRESET_480, Gdiplus::RectF(pX + pW + pGap, pY2, pW, pH), L"480p / 15 FPS", BtnKind::Preset, g_ddRes.selected == 3 && g_ddFps.selected == 0 });
	} else if (g_activeTab == Tab::Devices) {
		g_buttons.push_back({ ID_REFRESH_DEVICES, Gdiplus::RectF(cx + cardW - S(208.0f), S(64.0f), S(208.0f), S(36.0f)), L"Atualizar dispositivos", BtnKind::Outline });

		// Card 1: Webcam (y=124, h=118)
		g_buttons.push_back({ ID_TOGGLE_WEBCAM, Gdiplus::RectF(cx + cardW - S(134.0f), S(138.0f), S(112.0f), S(26.0f)),
			g_webcamEnabled ? L"Ativada" : L"Desativada", BtnKind::Toggle, false, g_webcamEnabled });
		float wCam = (cardW - S(80.0f)) * 0.44f;
		float wPos = (cardW - S(80.0f)) * 0.30f;
		float wSize = (cardW - S(80.0f)) - wCam - wPos;
		g_ddWebcam.rect = Gdiplus::RectF(cx + S(22.0f), S(190.0f), wCam, ddH);
		g_ddCamPos.rect = Gdiplus::RectF(cx + S(40.0f) + wCam, S(190.0f), wPos, ddH);
		g_ddCamSize.rect = Gdiplus::RectF(cx + S(58.0f) + wCam + wPos, S(190.0f), wSize, ddH);

		// Card 2: Microfone (y=254, h=104)
		g_buttons.push_back({ ID_TOGGLE_MIC, Gdiplus::RectF(cx + cardW - S(134.0f), S(268.0f), S(112.0f), S(26.0f)),
			g_micEnabled ? L"Ativado" : L"Desativado", BtnKind::Toggle, false, g_micEnabled });
		g_ddMic.rect = Gdiplus::RectF(cx + S(22.0f), S(308.0f), cardW - S(44.0f), ddH);

		g_visibleDropdowns = { &g_ddWebcam, &g_ddCamPos, &g_ddCamSize, &g_ddMic };

		// Card 3: Ganho (y=370, h=140)
		g_buttons.push_back({ ID_RESET_GAIN, Gdiplus::RectF(cx + cardW - S(154.0f), S(382.0f), S(132.0f), S(30.0f)), L"Resetar 100%", BtnKind::Outline });
		g_gainSliderRect = Gdiplus::RectF(cx + S(26.0f), S(424.0f), cardW - S(220.0f), S(22.0f));
		g_buttons.push_back({ ID_TOGGLE_MONITOR, Gdiplus::RectF(cx + cardW - S(134.0f), S(474.0f), S(112.0f), S(26.0f)),
			g_monitorMic ? L"Ativado" : L"Desativado", BtnKind::Toggle, false, g_monitorMic });

		// Card 4: Atalhos de Teclado (y=522, h=86)
		float hkGap = S(14.0f);
		float hkW = (cardW - S(44.0f) - hkGap * 2.0f) / 3.0f;
		float hkX = cx + S(22.0f);
		std::wstring hkStart = g_capturingHotkey == 1
			? std::wstring(T(L"Pressione uma tecla...", L"Press a key..."))
			: std::wstring(T(L"Gravar: ", L"Record: ")) + TrW(FormatHotkey(g_hkStart));
		std::wstring hkPause = g_capturingHotkey == 2
			? std::wstring(T(L"Pressione uma tecla...", L"Press a key..."))
			: std::wstring(T(L"Pausar: ", L"Pause: ")) + TrW(FormatHotkey(g_hkPause));
		std::wstring hkStop = g_capturingHotkey == 3
			? std::wstring(T(L"Pressione uma tecla...", L"Press a key..."))
			: std::wstring(T(L"Encerrar: ", L"Stop: ")) + TrW(FormatHotkey(g_hkStop));
		g_buttons.push_back({ ID_HK_START, Gdiplus::RectF(hkX, S(558.0f), hkW, S(36.0f)),
			hkStart, BtnKind::Hotkey, g_capturingHotkey == 1 });
		g_buttons.push_back({ ID_HK_PAUSE, Gdiplus::RectF(hkX + hkW + hkGap, S(558.0f), hkW, S(36.0f)),
			hkPause, BtnKind::Hotkey, g_capturingHotkey == 2 });
		g_buttons.push_back({ ID_HK_STOP, Gdiplus::RectF(hkX + (hkW + hkGap) * 2.0f, S(558.0f), hkW, S(36.0f)),
			hkStop, BtnKind::Hotkey, g_capturingHotkey == 3 });
	}

	SyncEditVisibility();
}

static Gdiplus::RectF GetDropdownMenuRect(const UiDropdown& dd, int ch) {
	float itemH = S(34.0f);
	float menuH = itemH * (float)dd.options.size() + S(8.0f);
	float yDown = dd.rect.Y + dd.rect.Height + S(6.0f);
	Gdiplus::RectF down(dd.rect.X, yDown, dd.rect.Width, menuH);

	// Sempre abre para baixo, inclusive por cima do cartao "Pasta de
	// salvamento". Se nao couber na janela, sobe apenas o suficiente para
	// caber (nunca inverte para cima).
	float maxY = (float)ch - S(8.0f) - menuH;
	if (down.Y > maxY) down.Y = maxY;
	if (down.Y < S(4.0f)) down.Y = S(4.0f);
	return down;
}

// Os campos de texto sao janelas EDIT filhas de verdade e aparecem SEMPRE
// por cima do que a janela principal desenha. Enquanto um dropdown estiver
// aberto, esconde os EDITs cobertos pelo menu; ao fechar, mostra de novo.
static void SyncEditVisibility() {
	if (!g_main) return;
	RECT rc;
	GetClientRect(g_main, &rc);

	Gdiplus::RectF menuRect;
	bool hasMenu = false;
	if (g_openDropdownId != ID_NONE) {
		for (UiDropdown* dd : g_visibleDropdowns) {
			if (dd->id != g_openDropdownId) continue;
			if (!dd->options.empty()) {
				menuRect = GetDropdownMenuRect(*dd, rc.bottom);
				hasMenu = true;
			}
			break;
		}
	}

	for (const EditFrame& ef : g_editFrames) {
		bool covered = hasMenu && menuRect.IntersectsWith(ef.rect);
		ShowWindow(ef.hwnd, covered ? SW_HIDE : SW_SHOW);
	}
}

static void InvalidateWidgetId(int id, int ch) {
	if (id == ID_NONE) return;
	for (const UiButton& b : g_buttons) {
		if (b.id == id) {
			RECT r = { (LONG)floorf(b.rect.X) - 2, (LONG)floorf(b.rect.Y) - 2, (LONG)ceilf(b.rect.X + b.rect.Width) + 2, (LONG)ceilf(b.rect.Y + b.rect.Height) + 2 };
			InvalidateRect(g_main, &r, FALSE);
			return;
		}
	}
	for (UiDropdown* dd : g_visibleDropdowns) {
		if (dd->id == id) {
			RECT r = { (LONG)floorf(dd->rect.X) - 2, (LONG)floorf(dd->rect.Y) - 2, (LONG)ceilf(dd->rect.X + dd->rect.Width) + 2, (LONG)ceilf(dd->rect.Y + dd->rect.Height) + 2 };
			InvalidateRect(g_main, &r, FALSE);
			return;
		}
	}
	(void)ch;
}

static void AddRoundedRect(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float radius) {
	float d = radius * 2.0f;
	if (d > w) d = w;
	if (d > h) d = h;
	if (d <= 0.0f) { path.AddRectangle(Gdiplus::RectF(x, y, w, h)); return; }
	path.AddArc(x, y, d, d, 180.0f, 90.0f);
	path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
	path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
	path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
	path.CloseFigure();
}

static void DrawRoundRectG(Gdiplus::Graphics& g, float x, float y, float w, float h, float radius,
	Gdiplus::Color fill, Gdiplus::Color border, float borderWidth = 1.0f) {
	Gdiplus::GraphicsPath path;
	AddRoundedRect(path, x, y, w, h, radius);
	Gdiplus::SolidBrush fillBrush(fill);
	g.FillPath(&fillBrush, &path);
	if (border.GetA() > 0 && borderWidth > 0.0f) {
		Gdiplus::Pen borderPen(border, borderWidth);
		g.DrawPath(&borderPen, &path);
	}
}

static void DrawTextW(Gdiplus::Graphics& g, const wchar_t* text, float x, float y, float w, float h,
	float size, Gdiplus::FontStyle style, Gdiplus::Color color,
	Gdiplus::StringAlignment hAlign = Gdiplus::StringAlignmentNear,
	Gdiplus::StringAlignment vAlign = Gdiplus::StringAlignmentCenter) {
	text = Tr(text);
	Gdiplus::FontFamily family(L"Segoe UI");
	Gdiplus::Font font(&family, size, style, Gdiplus::UnitPixel);
	Gdiplus::StringFormat fmt;
	fmt.SetAlignment(hAlign);
	fmt.SetLineAlignment(vAlign);
	fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
	fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
	Gdiplus::SolidBrush brush(color);
	g.DrawString(text, -1, &font, Gdiplus::RectF(x, y, w, h), &fmt, &brush);
}

static void DrawButtonG(Gdiplus::Graphics& g, const UiButton& btn) {
	float x = btn.rect.X, y = btn.rect.Y, w = btn.rect.Width, h = btn.rect.Height;
	bool hov = (g_hoverId == btn.id);

	if (btn.kind == BtnKind::Scale) {
		DrawRoundRectG(g, x, y, w, h, S(7.0f),
			hov ? Gdiplus::Color(255, 44, 44, 50) : Gdiplus::Color(255, 30, 30, 35),
			hov ? Gdiplus::Color(255, 74, 222, 128) : Gdiplus::Color(255, 60, 60, 66), 1.0f);
		DrawTextW(g, btn.text.c_str(), x, y, w, h, S(12.5f),
			btn.id == ID_SCALE_RESET ? Gdiplus::FontStyleRegular : Gdiplus::FontStyleBold,
			Gdiplus::Color(255, 228, 245, 234), Gdiplus::StringAlignmentCenter);
		return;
	}

	if (btn.kind == BtnKind::TitleMin || btn.kind == BtnKind::TitleMax || btn.kind == BtnKind::TitleClose) {
		if (hov) {
			DrawRoundRectG(g, x, y, w, h, S(6.0f),
				btn.kind == BtnKind::TitleClose ? Gdiplus::Color(255, 196, 43, 62) : Gdiplus::Color(255, 40, 40, 46),
				Gdiplus::Color(0, 0, 0, 0), 0.0f);
		}
		Gdiplus::Pen iconPen(Gdiplus::Color(255, 208, 230, 216), 1.4f);
		float cx = x + w * 0.5f, cy = y + h * 0.5f;
		float d = S(5.0f);
		if (btn.kind == BtnKind::TitleMin) {
			g.DrawLine(&iconPen, cx - d, cy + 1.0f, cx + d, cy + 1.0f);
		} else if (btn.kind == BtnKind::TitleMax) {
			g.DrawRectangle(&iconPen, cx - d, cy - d, d * 2.0f, d * 2.0f);
		} else {
			g.DrawLine(&iconPen, cx - d, cy - d, cx + d, cy + d);
			g.DrawLine(&iconPen, cx + d, cy - d, cx - d, cy + d);
		}
		return;
	}

	if (btn.kind == BtnKind::Nav) {
		Gdiplus::GraphicsPath path;
		AddRoundedRect(path, x, y, w, h, S(12.0f));
		if (btn.active) {
			Gdiplus::LinearGradientBrush glow(Gdiplus::RectF(x, y, w, h),
				Gdiplus::Color(255, 34, 197, 94), Gdiplus::Color(255, 21, 128, 61),
				Gdiplus::LinearGradientModeHorizontal);
			g.FillPath(&glow, &path);
			Gdiplus::Pen border(Gdiplus::Color(255, 134, 239, 172), 1.0f);
			g.DrawPath(&border, &path);
		} else if (hov) {
			Gdiplus::SolidBrush hoverFill(Gdiplus::Color(255, 36, 36, 42));
			g.FillPath(&hoverFill, &path);
		}

		Gdiplus::Pen iconPen(btn.active ? Gdiplus::Color(255, 248, 255, 250) : Gdiplus::Color(255, 172, 174, 184), 1.7f);
		float cx = x + S(28.0f), cy = y + h * 0.5f;
		if (btn.id == ID_NAV_RECORD) {
			g.DrawLine(&iconPen, cx - S(9.0f), cy + S(4.0f), cx - S(9.0f), cy - S(2.0f));
			g.DrawLine(&iconPen, cx - S(4.5f), cy + S(8.0f), cx - S(4.5f), cy - S(8.0f));
			g.DrawLine(&iconPen, cx, cy + S(5.0f), cx, cy - S(5.0f));
			g.DrawLine(&iconPen, cx + S(4.5f), cy + S(8.0f), cx + S(4.5f), cy - S(7.0f));
			g.DrawLine(&iconPen, cx + S(9.0f), cy + S(3.0f), cx + S(9.0f), cy - S(3.0f));
		} else if (btn.id == ID_NAV_DEVICES) {
			Gdiplus::GraphicsPath micHead;
			AddRoundedRect(micHead, cx - S(4.5f), cy - S(10.0f), S(9.0f), S(13.0f), S(4.5f));
			g.DrawPath(&iconPen, &micHead);
			g.DrawArc(&iconPen, cx - S(8.0f), cy - S(5.0f), S(16.0f), S(13.0f), 0.0f, 180.0f);
			g.DrawLine(&iconPen, cx, cy + S(8.0f), cx, cy + S(11.0f));
			g.DrawLine(&iconPen, cx - S(4.5f), cy + S(11.0f), cx + S(4.5f), cy + S(11.0f));
		} else {
			g.DrawRectangle(&iconPen, cx - S(9.0f), cy - S(4.0f), S(18.0f), S(12.0f));
			g.DrawLine(&iconPen, cx - S(9.0f), cy - S(4.0f), cx - S(5.5f), cy - S(8.0f));
			g.DrawLine(&iconPen, cx - S(5.5f), cy - S(8.0f), cx + S(1.5f), cy - S(8.0f));
			g.DrawLine(&iconPen, cx + S(1.5f), cy - S(8.0f), cx + S(3.5f), cy - S(4.0f));
		}

		DrawTextW(g, btn.text.c_str(), x + S(52.0f), y, w - S(60.0f), h, S(14.5f),
			btn.active ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular,
			btn.active ? Gdiplus::Color(255, 250, 255, 252) : Gdiplus::Color(255, 202, 204, 214));
		return;
	}

	if (btn.kind == BtnKind::Primary) {
		Gdiplus::GraphicsPath path;
		AddRoundedRect(path, x, y, w, h, S(13.0f));
		bool rec = (g_isRecording && btn.id == ID_START_RECORD);
		// Botao primario em cinza escuro neutro (pedido do usuario). O vermelho
		// de "Parar gravacao" continua sendo usado apenas durante a gravacao.
		Gdiplus::LinearGradientBrush brush(Gdiplus::RectF(x, y, w, h),
			rec ? Gdiplus::Color(255, 224, 64, 96) : (hov ? Gdiplus::Color(255, 78, 78, 88) : Gdiplus::Color(255, 64, 64, 72)),
			rec ? Gdiplus::Color(255, 178, 42, 74) : (hov ? Gdiplus::Color(255, 56, 56, 66) : Gdiplus::Color(255, 44, 44, 52)),
			Gdiplus::LinearGradientModeHorizontal);
		g.FillPath(&brush, &path);

		float ix = x + S(26.0f), iy = y + h * 0.5f;
		Gdiplus::SolidBrush iconBrush(Gdiplus::Color(255, 255, 255, 255));
		if (rec) {
			g.FillRectangle(&iconBrush, ix - S(5.5f), iy - S(5.5f), S(11.0f), S(11.0f));
		} else {
			Gdiplus::PointF tri[3] = { Gdiplus::PointF(ix - S(4.0f), iy - S(7.0f)), Gdiplus::PointF(ix - S(4.0f), iy + S(7.0f)), Gdiplus::PointF(ix + S(8.0f), iy) };
			g.FillPolygon(&iconBrush, tri, 3);
		}
		DrawTextW(g, btn.text.c_str(), x + S(18.0f), y, w - S(18.0f), h, S(15.0f), Gdiplus::FontStyleBold,
			Gdiplus::Color(255, 255, 255, 255), Gdiplus::StringAlignmentCenter);
		return;
	}

	if (btn.kind == BtnKind::Toggle) {
		Gdiplus::GraphicsPath path;
		AddRoundedRect(path, x, y, w, h, h * 0.5f);
		if (btn.toggleOn) {
			Gdiplus::LinearGradientBrush bg(Gdiplus::RectF(x, y, w, h),
				Gdiplus::Color(255, 34, 197, 94), Gdiplus::Color(255, 21, 128, 61),
				Gdiplus::LinearGradientModeHorizontal);
			g.FillPath(&bg, &path);
		} else {
			Gdiplus::SolidBrush bg(hov ? Gdiplus::Color(255, 44, 44, 50) : Gdiplus::Color(255, 34, 34, 40));
			g.FillPath(&bg, &path);
			Gdiplus::Pen border(Gdiplus::Color(255, 62, 62, 68), 1.0f);
			g.DrawPath(&border, &path);
		}
		Gdiplus::SolidBrush knob(btn.toggleOn ? Gdiplus::Color(255, 255, 255, 255) : Gdiplus::Color(255, 162, 164, 174));
		float pad = S(4.5f);
		float kd = h - pad * 2.0f;
		float kx = btn.toggleOn ? (x + w - kd - pad) : (x + pad);
		g.FillEllipse(&knob, kx, y + pad, kd, kd);
		DrawTextW(g, btn.text.c_str(), btn.toggleOn ? x + S(4.0f) : x + S(22.0f), y, w - S(24.0f), h,
			S(13.0f), Gdiplus::FontStyleBold,
			btn.toggleOn ? Gdiplus::Color(255, 255, 255, 255) : Gdiplus::Color(255, 182, 184, 194),
			Gdiplus::StringAlignmentCenter);
		return;
	}

	if (btn.kind == BtnKind::Hotkey) {
		DrawRoundRectG(g, x, y, w, h, S(10.0f),
			btn.active ? Gdiplus::Color(255, 20, 83, 45) : (hov ? Gdiplus::Color(255, 38, 38, 44) : Gdiplus::Color(255, 24, 24, 29)),
			btn.active ? Gdiplus::Color(255, 74, 222, 128) : (hov ? Gdiplus::Color(255, 34, 160, 78) : Gdiplus::Color(255, 56, 56, 62)),
			1.1f);
		DrawTextW(g, btn.text.c_str(), x + S(10.0f), y, w - S(20.0f), h, S(13.0f),
			btn.active ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular,
			Gdiplus::Color(255, 238, 250, 244), Gdiplus::StringAlignmentCenter);
		return;
	}

	bool outline = (btn.kind == BtnKind::Outline);
	bool preset = (btn.kind == BtnKind::Preset);
	Gdiplus::Color fill = outline ? (hov ? Gdiplus::Color(255, 40, 40, 46) : Gdiplus::Color(255, 30, 30, 35))
		: (preset && btn.active ? Gdiplus::Color(255, 20, 60, 36) : (hov ? Gdiplus::Color(255, 36, 36, 42) : Gdiplus::Color(255, 24, 24, 29)));
	Gdiplus::Color border = outline ? Gdiplus::Color(255, 34, 197, 94)
		: (preset && btn.active ? Gdiplus::Color(255, 74, 222, 128) : (hov ? Gdiplus::Color(255, 88, 88, 96) : Gdiplus::Color(255, 52, 52, 58)));

	DrawRoundRectG(g, x, y, w, h, preset ? S(12.0f) : S(10.0f), fill, border, (outline || (preset && btn.active)) ? 1.2f : 1.0f);

	if (btn.id == ID_CHOOSE_FOLDER) {
		Gdiplus::SolidBrush folderFill(Gdiplus::Color(255, 74, 222, 128));
		Gdiplus::GraphicsPath fp;
		AddRoundedRect(fp, x + S(16.0f), y + h * 0.5f - S(5.5f), S(16.0f), S(12.0f), S(2.5f));
		g.FillPath(&folderFill, &fp);
		g.FillRectangle(&folderFill, x + S(16.0f), y + h * 0.5f - S(8.0f), S(7.0f), S(3.5f));
	}
	if (preset) {
		Gdiplus::Pen monPen(btn.active ? Gdiplus::Color(255, 192, 255, 210) : Gdiplus::Color(255, 182, 184, 194), 1.4f);
		float mx = x + S(16.0f), my = y + h * 0.5f - S(6.0f);
		g.DrawRectangle(&monPen, mx, my, S(15.0f), S(10.0f));
		g.DrawLine(&monPen, mx + S(4.5f), my + S(12.5f), mx + S(10.5f), my + S(12.5f));
		g.DrawLine(&monPen, mx + S(7.5f), my + S(10.0f), mx + S(7.5f), my + S(12.5f));
	}

	float textOff = (btn.id == ID_CHOOSE_FOLDER) ? S(18.0f) : (preset ? S(22.0f) : 0.0f);
	DrawTextW(g, btn.text.c_str(), x + textOff, y, w - textOff, h, S(13.5f),
		(preset && btn.active) ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular,
		Gdiplus::Color(255, 234, 250, 240), Gdiplus::StringAlignmentCenter);
}

static void DrawDropdownG(Gdiplus::Graphics& g, const UiDropdown& dd) {
	float x = dd.rect.X, y = dd.rect.Y, w = dd.rect.Width, h = dd.rect.Height;
	bool open = (g_openDropdownId == dd.id);
	bool hov = (g_hoverId == dd.id);

	DrawTextW(g, dd.label.c_str(), x, y - S(20.0f), w, S(18.0f), S(11.0f), Gdiplus::FontStyleBold,
		Gdiplus::Color(255, 142, 144, 154));

	DrawRoundRectG(g, x, y, w, h, S(10.0f),
		(open || hov) ? Gdiplus::Color(255, 34, 34, 39) : Gdiplus::Color(255, 24, 24, 29),
		open ? Gdiplus::Color(255, 74, 222, 128) : (hov ? Gdiplus::Color(255, 94, 94, 102) : Gdiplus::Color(255, 52, 52, 58)),
		1.1f);

	DrawTextW(g, dd.Current().c_str(), x + S(14.0f), y, w - S(38.0f), h, S(14.0f), Gdiplus::FontStyleRegular,
		Gdiplus::Color(255, 242, 255, 246));

	Gdiplus::Pen arrowPen(Gdiplus::Color(255, 178, 180, 190), 1.6f);
	float ax = x + w - S(22.0f), ay = y + h * 0.5f - S(2.0f);
	g.DrawLine(&arrowPen, ax, ay, ax + S(4.5f), ay + S(4.5f));
	g.DrawLine(&arrowPen, ax + S(4.5f), ay + S(4.5f), ax + S(9.0f), ay);
}

static void DrawOpenDropdownMenu(Gdiplus::Graphics& g, int ch) {
	if (g_openDropdownId == ID_NONE) return;
	UiDropdown* target = nullptr;
	for (UiDropdown* dd : g_visibleDropdowns) {
		if (dd->id == g_openDropdownId) { target = dd; break; }
	}
	if (!target || target->options.empty()) return;

	Gdiplus::RectF mr = GetDropdownMenuRect(*target, ch);
	float itemH = S(34.0f);

	DrawRoundRectG(g, mr.X, mr.Y, mr.Width, mr.Height, S(10.0f),
		Gdiplus::Color(252, 27, 27, 31), Gdiplus::Color(255, 34, 197, 94), 1.2f);

	for (int i = 0; i < (int)target->options.size(); ++i) {
		float iy = mr.Y + S(4.0f) + i * itemH;
		bool isSel = (i == target->selected);
		bool isHov = (i == g_hoverOptionIdx);
		if (isSel || isHov) {
			DrawRoundRectG(g, mr.X + S(4.0f), iy, mr.Width - S(8.0f), itemH - S(2.0f), S(7.0f),
				isHov ? Gdiplus::Color(255, 30, 120, 58) : Gdiplus::Color(255, 20, 60, 36),
				Gdiplus::Color(0, 0, 0, 0), 0.0f);
		}
		DrawTextW(g, target->options[i].c_str(), mr.X + S(14.0f), iy, mr.Width - S(28.0f), itemH,
			S(14.0f), isSel ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular,
			Gdiplus::Color(255, 242, 255, 248));
	}
}

static void DrawEditFrames(Gdiplus::Graphics& g) {
	for (const EditFrame& ef : g_editFrames) {
		DrawRoundRectG(g, ef.rect.X, ef.rect.Y, ef.rect.Width, ef.rect.Height,
			S(10.0f), Gdiplus::Color(255, 24, 24, 29), Gdiplus::Color(255, 52, 52, 58), 1.0f);

		// Quando um dropdown aberto cobre o EDIT, o controle filho fica
		// oculto (senao seria desenhado por cima do menu). Para as partes do
		// campo que continuam visiveis fora do menu, desenha o texto aqui no
		// pai, com a mesma fonte e cor do EDIT.
		if (!IsWindowVisible(ef.hwnd)) {
			wchar_t text[1024] = {};
			GetWindowTextW(ef.hwnd, text, 1024);
			if (text[0]) {
				DrawTextW(g, text, ef.rect.X + S(11.0f), ef.rect.Y,
					ef.rect.Width - S(22.0f), ef.rect.Height, S(15.0f),
					Gdiplus::FontStyleRegular, Gdiplus::Color(255, 242, 255, 248));
			}
		}
	}
}

static void DrawGainSlider(Gdiplus::Graphics& g) {
	float x = g_gainSliderRect.X;
	float y = g_gainSliderRect.Y + S(6.0f);
	float w = g_gainSliderRect.Width;
	float h = S(8.0f);
	float ratio = std::clamp(g_micGainPercent / 200.0f, 0.0f, 1.0f);
	float fillW = w * ratio;

	DrawRoundRectG(g, x, y, w, h, S(4.0f), Gdiplus::Color(255, 24, 24, 29), Gdiplus::Color(255, 54, 54, 60), 1.0f);
	if (fillW > S(2.0f)) {
		Gdiplus::GraphicsPath fp;
		AddRoundedRect(fp, x, y, fillW, h, S(4.0f));
		Gdiplus::LinearGradientBrush fb(Gdiplus::RectF(x, y, fillW, h),
			Gdiplus::Color(255, 21, 128, 61), Gdiplus::Color(255, 74, 222, 128),
			Gdiplus::LinearGradientModeHorizontal);
		g.FillPath(&fb, &fp);
	}

	float midX = x + w * 0.5f;
	Gdiplus::Pen notchPen(Gdiplus::Color(150, 180, 220, 190), 1.5f);
	g.DrawLine(&notchPen, midX, y - S(4.0f), midX, y + h + S(4.0f));

	float tx = x + fillW, ty = y + h * 0.5f;
	Gdiplus::SolidBrush thumbGlow(Gdiplus::Color(85, 92, 255, 148));
	g.FillEllipse(&thumbGlow, tx - S(12.0f), ty - S(12.0f), S(24.0f), S(24.0f));
	Gdiplus::SolidBrush thumbCore(Gdiplus::Color(255, 245, 255, 248));
	g.FillEllipse(&thumbCore, tx - S(8.0f), ty - S(8.0f), S(16.0f), S(16.0f));
	Gdiplus::Pen thumbRing(Gdiplus::Color(255, 34, 197, 94), 2.2f);
	g.DrawEllipse(&thumbRing, tx - S(8.0f), ty - S(8.0f), S(16.0f), S(16.0f));

	const wchar_t* ticks[] = { L"0%", L"50%", L"100% (Padr\u00E3o)", L"150%", L"200%" };
	for (int i = 0; i < 5; ++i) {
		float lx = x + (w * i / 4.0f);
		// Slight inward nudge for edge labels so "0%" and "200%" don't clip out of the card.
		float drawX = lx - S(55.0f);
		if (i == 0) drawX = x - S(6.0f);
		if (i == 4) drawX = x + w - S(104.0f);
		Gdiplus::StringAlignment align = (i == 0 ? Gdiplus::StringAlignmentNear : (i == 4 ? Gdiplus::StringAlignmentFar : Gdiplus::StringAlignmentCenter));
		DrawTextW(g, ticks[i], drawX, y + S(13.0f), S(110.0f), S(16.0f), S(11.0f), Gdiplus::FontStyleRegular,
			Gdiplus::Color(255, 138, 158, 146), align);
	}

	wchar_t badge[64];
	if (g_micGainPercent <= 0) swprintf_s(badge, T(L"0%% (Mudo)", L"0%% (Muted)"));
	else swprintf_s(badge, L"%d%% (%+.1f dB)", g_micGainPercent, 20.0 * log10(g_micGainPercent / 100.0));

	DrawRoundRectG(g, x + w + S(22.0f), y - S(12.0f), S(150.0f), S(32.0f), S(10.0f),
		Gdiplus::Color(255, 28, 28, 32), Gdiplus::Color(255, 34, 120, 64), 1.2f);
	DrawTextW(g, badge, x + w + S(22.0f), y - S(12.0f), S(150.0f), S(32.0f), S(13.0f), Gdiplus::FontStyleBold,
		Gdiplus::Color(255, 236, 250, 242), Gdiplus::StringAlignmentCenter);
}

static void UpdateGainFromMouseX(int mouseX) {
	float w = g_gainSliderRect.Width;
	if (w <= 0.0f) return;
	float rel = (float)mouseX - g_gainSliderRect.X;
	rel = std::clamp(rel, 0.0f, w);
	g_micGainPercent = (int)std::round((rel / w) * 200.0f);
	RECT inv = { (LONG)g_gainSliderRect.X - 20, (LONG)g_gainSliderRect.Y - 20,
		(LONG)(g_gainSliderRect.X + g_gainSliderRect.Width + S(180.0f)), (LONG)(g_gainSliderRect.Y + S(50.0f)) };
	InvalidateRect(g_main, &inv, FALSE);
}

static void ApplyUiScale(float newScale) {
	g_uiScale = std::clamp(newScale, 0.75f, 1.50f);
	if (!SaveSettings() && !g_uiScaleSaveWarningShown) {
		g_uiScaleSaveWarningShown = true;
		MessageBoxW(g_main, T(L"N\u00E3o foi poss\u00EDvel salvar as configura\u00E7\u00F5es da interface na pasta do aplicativo. Verifique as permiss\u00F5es.", L"Could not save the interface settings in the application folder. Check permissions."), L"Leaf", MB_OK | MB_ICONWARNING);
	}
	if (!IsZoomed(g_main)) {
		HMONITOR mon = MonitorFromWindow(g_main, MONITOR_DEFAULTTONEAREST);
		MONITORINFO mi = { sizeof(mi) };
		RECT work = { 0, 0, 1280, 720 };
		if (GetMonitorInfoW(mon, &mi)) work = mi.rcWork;
		int workW = work.right - work.left;
		int workH = work.bottom - work.top;

		int targetW = (std::min)((int)std::round(1220.0f * g_uiScale), workW - 24);
		int targetH = (std::min)((int)std::round(650.0f * g_uiScale), workH - 24);
		int x = work.left + (workW - targetW) / 2;
		int y = work.top + (workH - targetH) / 2;
		SetWindowPos(g_main, nullptr, x, y, targetW, targetH, SWP_NOZORDER | SWP_NOACTIVATE);
	}
	RECT rc;
	GetClientRect(g_main, &rc);
	LayoutUI(rc.right, rc.bottom);
	InvalidateRect(g_main, nullptr, FALSE);
}

static void HandleCommand(int id) {
	if (id == ID_SCALE_DOWN) { ApplyUiScale(g_uiScale - 0.10f); return; }
	if (id == ID_SCALE_UP) { ApplyUiScale(g_uiScale + 0.10f); return; }
	if (id == ID_SCALE_RESET) { ApplyUiScale(1.0f); return; }
	if (id == ID_LANG_TOGGLE) { g_langBr = !g_langBr; SaveSettings(); }
	if (id == ID_NAV_RECORD) { g_activeTab = Tab::Record; g_openDropdownId = ID_NONE; g_capturingHotkey = 0; SaveSettings(); }
	else if (id == ID_NAV_DEVICES) { g_activeTab = Tab::Devices; g_openDropdownId = ID_NONE; g_capturingHotkey = 0; SaveSettings(); }
	else if (id == ID_NAV_FOLDER) { std::wstring folder = TrimW(GetTextW(g_saveFolder)); DWORD attr = GetFileAttributesW(folder.c_str()); if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) ShellExecuteW(g_main, L"open", folder.c_str(), nullptr, nullptr, SW_SHOW); return; }
	else if (id == ID_CHOOSE_FOLDER) { std::wstring p = BrowseFolderW(T(L"Escolha a pasta de grava\u00E7\u00E3o", L"Choose the recording folder")); if (!p.empty()) { SetTextW(g_saveFolder, p); SaveSettings(); } }
	else if (id == ID_START_RECORD) { StartRecording(); return; }
	else if (id == ID_PAUSE_RECORD) { TogglePauseRecording(); return; }
	else if (id == ID_PRESET_1080_60) { g_ddRes.selected = 1; g_ddFps.selected = 3; SaveSettings(); }
	else if (id == ID_PRESET_1080_30) { g_ddRes.selected = 1; g_ddFps.selected = 2; SaveSettings(); }
	else if (id == ID_PRESET_720) { g_ddRes.selected = 2; g_ddFps.selected = 2; SaveSettings(); }
	else if (id == ID_PRESET_480) { g_ddRes.selected = 3; g_ddFps.selected = 0; SaveSettings(); }
	else if (id == ID_TOGGLE_WEBCAM) { g_webcamEnabled = !g_webcamEnabled; UpdateCamPreviewForSelection(true); SaveSettings(); }
	else if (id == ID_TOGGLE_MIC) { g_micEnabled = !g_micEnabled; SaveSettings(); }
	else if (id == ID_REFRESH_DEVICES) { RefreshDeviceLists(); UpdateCamPreviewForSelection(true); SaveSettings(); }
	else if (id == ID_RESET_GAIN) { g_micGainPercent = 100; SaveSettings(); }
	else if (id == ID_TOGGLE_MONITOR) { g_monitorMic = !g_monitorMic; UpdateMicMonitor(); SaveSettings(); }
	else if (id == ID_HK_START) { g_capturingHotkey = (g_capturingHotkey == 1) ? 0 : 1; SetFocus(g_main); }
	else if (id == ID_HK_PAUSE) { g_capturingHotkey = (g_capturingHotkey == 2) ? 0 : 2; SetFocus(g_main); }
	else if (id == ID_HK_STOP) { g_capturingHotkey = (g_capturingHotkey == 3) ? 0 : 3; SetFocus(g_main); }
	else if (id == ID_WIN_MIN) { ShowWindow(g_main, SW_MINIMIZE); return; }
	else if (id == ID_WIN_MAX) { ShowWindow(g_main, IsZoomed(g_main) ? SW_RESTORE : SW_MAXIMIZE); SaveSettings(); return; }
	else if (id == ID_WIN_CLOSE) { DestroyWindow(g_main); return; }

	RECT rc;
	GetClientRect(g_main, &rc);
	LayoutUI(rc.right, rc.bottom);
	InvalidateRect(g_main, nullptr, FALSE);
}

static LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
	switch (msg) {
	case WM_CREATE: {
		auto mkEdit = [&](const wchar_t* txt) {
			return CreateWindowExW(0, L"EDIT", txt, WS_CHILD | ES_AUTOHSCROLL, 0, 0, 100, 22, hWnd, nullptr, g_hInstance, nullptr);
		};

		g_saveFolder = mkEdit(VideosFolderW().c_str());

		if (!g_pendingSavedFolder.empty()) SetTextW(g_saveFolder, g_pendingSavedFolder);
		RefreshDeviceLists();
		g_prewarmThread = CreateThread(nullptr, 0, PrewarmThread, nullptr, 0, nullptr);
		UpdateCamPreviewForSelection(false);
		RegisterAllHotkeys();

		RECT rc;
		GetClientRect(hWnd, &rc);
		LayoutUI(rc.right, rc.bottom);
		break;
	}
	case WM_USER + 1: {
		RECT rc;
		GetClientRect(hWnd, &rc);
		LayoutUI(rc.right, rc.bottom);
		UpdateMicMonitor();
		InvalidateRect(hWnd, nullptr, FALSE);
		break;
	}
	case WM_USER + 2: {
		ShowTrayNotification(T(L"Leaf - Grava\u00E7\u00E3o conclu\u00EDda", L"Leaf - Recording complete"),
			TW(L"Salvo em: ", L"Saved to: ") + g_lastRecording);
		break;
	}
	case WM_HOTKEY: {
		if (wParam == 1 && !g_isRecording) StartRecording();
		else if (wParam == 2 && g_isRecording) TogglePauseRecording();
		else if (wParam == 3 && g_isRecording) StopRecording();
		break;
	}
	case WM_KEYDOWN:
	case WM_SYSKEYDOWN: {
		if (g_capturingHotkey != 0) {
			UINT vk = (UINT)wParam;
			if (vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL ||
				vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT ||
				vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU ||
				vk == VK_LWIN || vk == VK_RWIN) {
				return 0;
			}
			if (vk == VK_ESCAPE) {
				g_capturingHotkey = 0;
			} else {
				UINT mods = 0;
				if (GetKeyState(VK_CONTROL) & 0x8000) mods |= MOD_CONTROL;
				if (GetKeyState(VK_SHIFT) & 0x8000) mods |= MOD_SHIFT;
				if (GetKeyState(VK_MENU) & 0x8000) mods |= MOD_ALT;
				HotkeyBinding* target = (g_capturingHotkey == 1) ? &g_hkStart : (g_capturingHotkey == 2 ? &g_hkPause : &g_hkStop);
				target->mods = mods;
				target->vk = vk;
				g_capturingHotkey = 0;
				RegisterAllHotkeys();
				SaveSettings();
			}
			RECT rc;
			GetClientRect(hWnd, &rc);
			LayoutUI(rc.right, rc.bottom);
			InvalidateRect(hWnd, nullptr, FALSE);
			return 0;
		}
		break;
	}
	case WM_NCCALCSIZE: {
		// Janela sem tÃ­tulo/bordas: remove a Ã¡rea nÃ£o-cliente padrÃ£o. Sem isso,
		// WS_THICKFRAME faz o DWM desenhar a moldura de redimensionamento,
		// que aparece como a barra branca no topo. O redimensionamento
		// continua funcionando pelo WM_NCHITTEST abaixo.
		if (wParam == TRUE) return 0;
		break;
	}
	case WM_NCACTIVATE: {
		// Janela sem moldura: se o DefWindowProc tratar a ativaÃ§Ã£o, o Windows
		// pinta a moldura nÃ£o-cliente (faixa clara de ~10 px) POR CIMA do
		// conteÃºdo quando a janela perde o foco (menu Iniciar, notificaÃ§Ã£o,
		// fim da gravaÃ§Ã£o). O lParam -1 atualiza o estado sem repintar a
		// moldura e o cliente inteiro Ã© redesenhado no WM_PAINT.
		DefWindowProcW(hWnd, WM_NCACTIVATE, wParam, (LPARAM)-1);
		InvalidateRect(hWnd, nullptr, FALSE);
		return TRUE;
	}
	case WM_GETMINMAXINFO: {
		MINMAXINFO* mmi = (MINMAXINFO*)lParam;
		mmi->ptMinTrackSize.x = 760;
		mmi->ptMinTrackSize.y = 480;

		// Como nÃ£o hÃ¡ Ã¡rea nÃ£o-cliente, ao maximizar a janela precisa ser
		// limitada Ã  Ã¡rea de trabalho do monitor (senÃ£o cobre a barra de tarefas).
		HMONITOR mon = MonitorFromWindow(hWnd, MONITOR_DEFAULTTONEAREST);
		MONITORINFO mi = { sizeof(mi) };
		if (GetMonitorInfoW(mon, &mi)) {
			mmi->ptMaxPosition.x = mi.rcWork.left - mi.rcMonitor.left;
			mmi->ptMaxPosition.y = mi.rcWork.top - mi.rcMonitor.top;
			mmi->ptMaxSize.x = mi.rcWork.right - mi.rcWork.left;
			mmi->ptMaxSize.y = mi.rcWork.bottom - mi.rcWork.top;
		}
		break;
	}
	case WM_SIZE: {
		LayoutUI(LOWORD(lParam), HIWORD(lParam));
		InvalidateRect(hWnd, nullptr, FALSE);
		break;
	}
	case WM_LBUTTONDOWN: {
		int mx = (short)LOWORD(lParam);
		int my = (short)HIWORD(lParam);
		Gdiplus::PointF pt((float)mx, (float)my);
		RECT rc;
		GetClientRect(hWnd, &rc);

		if (g_openDropdownId != ID_NONE) {
			UiDropdown* target = nullptr;
			for (UiDropdown* dd : g_visibleDropdowns) {
				if (dd->id == g_openDropdownId) { target = dd; break; }
			}
			if (target && !target->options.empty()) {
				float itemH = S(34.0f);
				Gdiplus::RectF menuRect = GetDropdownMenuRect(*target, rc.bottom);
				if (menuRect.Contains(pt)) {
					int idx = (int)((pt.Y - (menuRect.Y + S(4.0f))) / itemH);
					bool selectionChanged = false;
					if (idx >= 0 && idx < (int)target->options.size()) {
						selectionChanged = target->selected != idx;
						target->selected = idx;
					}
					g_openDropdownId = ID_NONE;
					g_hoverOptionIdx = -1;
					SyncEditVisibility();
					if (selectionChanged) {
						// Recalcula o layout para os presets refletirem a nova
						// resoluÃ§Ã£o/FPS imediatamente.
						RECT rc2; GetClientRect(hWnd, &rc2);
						LayoutUI(rc2.right, rc2.bottom);
						if (target->id == ID_DD_MIC) UpdateMicMonitor();
						if ((target->id == ID_DD_WEBCAM || target->id == ID_DD_CAMPOS || target->id == ID_DD_CAMSIZE) && g_webcamEnabled) {
							g_camPreviewUserHidden = false; // user changed cam settings: show preview again
							ShowCamPreviewWindow(true);
						}
						// Salva na hora qualquer dropdown alterado (microfone,
						// webcam, posicao/tamanho da camera, resolucao, FPS,
						// formato): nao depende de fechar o app.
						if (target->id == ID_DD_MIC) g_pendingSavedMic = target->Current();
						if (target->id == ID_DD_WEBCAM) g_pendingSavedWebcam = target->Current();
						SaveSettings();
					}
					InvalidateRect(hWnd, nullptr, FALSE);
					return 0;
				}
			}
			bool clickedOpenField = target && target->rect.Contains(pt);
			g_openDropdownId = ID_NONE;
			g_hoverOptionIdx = -1;
			SyncEditVisibility();
			InvalidateRect(hWnd, nullptr, FALSE);
			if (clickedOpenField) return 0;
		}

		for (UiDropdown* dd : g_visibleDropdowns) {
			if (dd->rect.Contains(pt)) {
				g_openDropdownId = dd->id;
				g_hoverOptionIdx = -1;
				SyncEditVisibility();
				InvalidateRect(hWnd, nullptr, FALSE);
				return 0;
			}
		}

		for (const UiButton& b : g_buttons) {
			if (b.rect.Contains(pt)) {
				HandleCommand(b.id);
				return 0;
			}
		}

		for (const EditFrame& ef : g_editFrames) {
			if (ef.rect.Contains(pt)) {
				SetFocus(ef.hwnd);
				return 0;
			}
		}

		if (g_activeTab == Tab::Devices) {
			Gdiplus::RectF hit(g_gainSliderRect.X - S(12.0f), g_gainSliderRect.Y - S(12.0f),
				g_gainSliderRect.Width + S(24.0f), g_gainSliderRect.Height + S(24.0f));
			if (hit.Contains(pt)) {
				g_draggingGain = true;
				SetCapture(hWnd);
				UpdateGainFromMouseX(mx);
				return 0;
			}
		}
		break;
	}
	case WM_MOUSEMOVE: {
		if (!g_trackingMouse) {
			TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hWnd, 0 };
			TrackMouseEvent(&tme);
			g_trackingMouse = true;
		}
		int mx = (short)LOWORD(lParam);
		int my = (short)HIWORD(lParam);
		if (g_draggingGain) {
			UpdateGainFromMouseX(mx);
			return 0;
		}
		RECT rc;
		GetClientRect(hWnd, &rc);
		Gdiplus::PointF pt((float)mx, (float)my);
		int newHover = ID_NONE;
		int newOpt = -1;

		if (g_openDropdownId != ID_NONE) {
			for (UiDropdown* dd : g_visibleDropdowns) {
				if (dd->id == g_openDropdownId) {
					float itemH = S(34.0f);
					Gdiplus::RectF menuRect = GetDropdownMenuRect(*dd, rc.bottom);
					if (menuRect.Contains(pt)) {
						newOpt = (int)((pt.Y - (menuRect.Y + S(4.0f))) / itemH);
						if (newOpt < 0 || newOpt >= (int)dd->options.size()) newOpt = -1;
					}
					break;
				}
			}
		}

		if (newOpt == -1) {
			for (const UiButton& b : g_buttons) {
				if (b.rect.Contains(pt)) { newHover = b.id; break; }
			}
			if (newHover == ID_NONE) {
				for (UiDropdown* dd : g_visibleDropdowns) {
					if (dd->rect.Contains(pt)) { newHover = dd->id; break; }
				}
			}
		}

		if (newHover != g_hoverId || newOpt != g_hoverOptionIdx) {
			int oldHover = g_hoverId;
			g_hoverId = newHover;
			g_hoverOptionIdx = newOpt;
			if (g_openDropdownId != ID_NONE) {
				InvalidateRect(hWnd, nullptr, FALSE);
			} else {
				InvalidateWidgetId(oldHover, rc.bottom);
				InvalidateWidgetId(newHover, rc.bottom);
			}
		}
		break;
	}
	case WM_MOUSELEAVE: {
		g_trackingMouse = false;
		if (g_hoverId != ID_NONE || g_hoverOptionIdx != -1) {
			int oldHover = g_hoverId;
			g_hoverId = ID_NONE;
			g_hoverOptionIdx = -1;
			RECT rc;
			GetClientRect(hWnd, &rc);
			if (g_openDropdownId != ID_NONE) InvalidateRect(hWnd, nullptr, FALSE);
			else InvalidateWidgetId(oldHover, rc.bottom);
		}
		break;
	}
	case WM_LBUTTONUP: {
		if (g_draggingGain) {
			g_draggingGain = false;
			ReleaseCapture();
			SaveSettings();
		}
		break;
	}
	case WM_ERASEBKGND:
		return TRUE;
	case WM_NCHITTEST: {
		POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
		ScreenToClient(hWnd, &pt);
		RECT rc;
		GetClientRect(hWnd, &rc);

		// Enquanto um dropdown estÃ¡ aberto, tudo dentro do menu e cliente:
		// sem isso, um menu que encoste na barra de tÃ­tulo viraria HTCAPTION
		// e o clique nos itens nao chegaria ao WM_LBUTTONDOWN.
		if (g_openDropdownId != ID_NONE) {
			for (UiDropdown* dd : g_visibleDropdowns) {
				if (dd->id != g_openDropdownId) continue;
				Gdiplus::RectF mr = GetDropdownMenuRect(*dd, rc.bottom);
				if (mr.Contains(Gdiplus::PointF((float)pt.x, (float)pt.y))) return HTCLIENT;
				break;
			}
		}

		if (!IsZoomed(hWnd)) {
			const int border = 8;
			bool left = pt.x < border, right = pt.x >= rc.right - border;
			bool top = pt.y < border, bottom = pt.y >= rc.bottom - border;
			if (top && left) return HTTOPLEFT;
			if (top && right) return HTTOPRIGHT;
			if (bottom && left) return HTBOTTOMLEFT;
			if (bottom && right) return HTBOTTOMRIGHT;
			if (left) return HTLEFT;
			if (right) return HTRIGHT;
			if (top) return HTTOP;
			if (bottom) return HTBOTTOM;
		}
		if (pt.y >= 0 && pt.y < (int)TitleH() && pt.x < rc.right - (int)S(330.0f)) return HTCAPTION;
		break;
	}
	case WM_CTLCOLOREDIT: {
		HDC hdcEdit = (HDC)wParam;
		SetBkColor(hdcEdit, RGB(24, 24, 29));
		SetTextColor(hdcEdit, RGB(242, 244, 255));
		static HBRUSH editBrush = CreateSolidBrush(RGB(24, 24, 29));
		return (LRESULT)editBrush;
	}
	case WM_PAINT: {
		PAINTSTRUCT ps;
		HDC hdc = BeginPaint(hWnd, &ps);
		RECT rc;
		GetClientRect(hWnd, &rc);
		int cw = rc.right > 0 ? rc.right : 1;
		int ch = rc.bottom > 0 ? rc.bottom : 1;

		// Desenha somente a regiÃ£o invÃ¡lida. Redesenhar a janela inteira
		// durante a gravaÃ§Ã£o consumia CPU que fazia falta ao FFmpeg,
		// causando quadros repetidos/travadas no vÃ­deo gravado.
		RECT pr = ps.rcPaint;
		if (pr.left < 0) pr.left = 0;
		if (pr.top < 0) pr.top = 0;
		if (pr.right > cw) pr.right = cw;
		if (pr.bottom > ch) pr.bottom = ch;
		int pw = pr.right - pr.left;
		int ph = pr.bottom - pr.top;
		if (pw <= 0 || ph <= 0) {
			EndPaint(hWnd, &ps);
			break;
		}

		HDC memDC = CreateCompatibleDC(hdc);
		HBITMAP memBmp = CreateCompatibleBitmap(hdc, pw, ph);
		HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

		Gdiplus::Graphics g(memDC);
		g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
		g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
		g.TranslateTransform(-(Gdiplus::REAL)pr.left, -(Gdiplus::REAL)pr.top);

		float th = TitleH();
		float sw = SideW();

		Gdiplus::SolidBrush titleBar(Gdiplus::Color(255, 14, 14, 17));
		g.FillRectangle(&titleBar, 0.0f, 0.0f, (float)cw, th);

		Gdiplus::SolidBrush sidebar(Gdiplus::Color(255, 22, 22, 26));
		g.FillRectangle(&sidebar, 0.0f, th, sw, (float)ch - th);

		Gdiplus::SolidBrush mainPanel(Gdiplus::Color(255, 18, 18, 21));
		g.FillRectangle(&mainPanel, sw, th, (float)cw - sw, (float)ch - th);

		Gdiplus::Pen topBorder(Gdiplus::Color(255, 44, 44, 50), 1.0f);
		g.DrawLine(&topBorder, 0.0f, th - 0.5f, (float)cw, th - 0.5f);
		Gdiplus::Pen sideBorder(Gdiplus::Color(255, 48, 48, 54), 1.0f);
		g.DrawLine(&sideBorder, sw - 0.5f, th, sw - 0.5f, (float)ch);

		DrawTextW(g, L"Leaf", S(16.0f), 0.0f, S(150.0f), th, S(14.0f), Gdiplus::FontStyleBold, Gdiplus::Color(255, 232, 250, 240));

		DrawTextW(g, L"Leaf", S(30.0f), S(64.0f), S(120.0f), S(32.0f), S(21.0f), Gdiplus::FontStyleBold, Gdiplus::Color(255, 244, 255, 249));
		DrawTextW(g, L"LEAF", S(30.0f), S(130.0f), S(160.0f), S(18.0f), S(11.0f), Gdiplus::FontStyleBold, Gdiplus::Color(255, 140, 142, 150));
		DrawTextW(g, L"Screen studio", S(30.0f), S(150.0f), S(160.0f), S(18.0f), S(12.5f), Gdiplus::FontStyleRegular, Gdiplus::Color(255, 140, 142, 150));

		float cx = sw + S(26.0f);
		float cardW = (float)cw - sw - S(52.0f);
		if (cardW < S(520.0f)) cardW = S(520.0f);

		// Nenhuma das abas tem cabecalho com anel/titulo agora (a pedido).
		if (g_activeTab == Tab::Record) {
			// Banner "Grave com qualidade e facilidade!" removido a pedido.
			// A aba comeca direto no card de formato/FPS.

			// Card 1: Formato e FPS (a UI que estava ao lado da resolucao subiu para o topo)
			DrawRoundRectG(g, cx, S(72.0f), cardW, S(86.0f), S(16.0f), Gdiplus::Color(255, 28, 28, 32), Gdiplus::Color(255, 52, 52, 58), 1.0f);

			// Card 2: Destino / Pasta de Gravacao (somente o campo + botao)
			DrawRoundRectG(g, cx, S(172.0f), cardW, S(76.0f), S(16.0f), Gdiplus::Color(255, 28, 28, 32), Gdiplus::Color(255, 52, 52, 58), 1.0f);

			// Card 3: Configuracao Rapida (RESOLUCAO + botao de gravacao e,
			// abaixo, os 4 presets em grade 2x2 com campos pequenos)
			DrawRoundRectG(g, cx, S(262.0f), cardW, S(173.0f), S(16.0f), Gdiplus::Color(255, 28, 28, 32), Gdiplus::Color(255, 52, 52, 58), 1.0f);
			DrawTextW(g, L"Configura\u00E7\u00E3o R\u00E1pida", cx + S(20.0f), S(268.0f), S(220.0f), S(20.0f), S(14.0f), Gdiplus::FontStyleBold, Gdiplus::Color(255, 238, 250, 244));
		} else if (g_activeTab == Tab::Devices) {
			// Cabecalho "Camera & Atalhos" removido a pedido; a aba comeca
			// direto no botao de atualizar dispositivos e nos cards.
			DrawRoundRectG(g, cx, S(124.0f), cardW, S(118.0f), S(16.0f), Gdiplus::Color(255, 28, 28, 32), Gdiplus::Color(255, 52, 52, 58), 1.0f);
			DrawRoundRectG(g, cx, S(254.0f), cardW, S(104.0f), S(16.0f), Gdiplus::Color(255, 28, 28, 32), Gdiplus::Color(255, 52, 52, 58), 1.0f);
			DrawRoundRectG(g, cx, S(370.0f), cardW, S(140.0f), S(16.0f), Gdiplus::Color(255, 28, 28, 32), Gdiplus::Color(255, 52, 52, 58), 1.0f);
			DrawRoundRectG(g, cx, S(522.0f), cardW, S(86.0f), S(16.0f), Gdiplus::Color(255, 28, 28, 32), Gdiplus::Color(255, 52, 52, 58), 1.0f);

			Gdiplus::SolidBrush greenIcon(Gdiplus::Color(255, 74, 222, 128));
			g.FillEllipse(&greenIcon, cx + S(22.0f), S(136.0f), S(28.0f), S(28.0f));
			Gdiplus::SolidBrush camDot(Gdiplus::Color(255, 244, 255, 249));
			g.FillEllipse(&camDot, cx + S(31.0f), S(145.0f), S(10.0f), S(10.0f));
			DrawTextW(g, L"Webcam (Overlay)", cx + S(60.0f), S(138.0f), S(200.0f), S(24.0f), S(14.5f), Gdiplus::FontStyleBold, Gdiplus::Color(255, 240, 250, 245));

			Gdiplus::GraphicsPath micBody;
			AddRoundedRect(micBody, cx + S(29.0f), S(264.0f), S(13.0f), S(18.0f), S(6.5f));
			g.FillPath(&greenIcon, &micBody);
			Gdiplus::Pen micArc(Gdiplus::Color(255, 34, 197, 94), 2.0f);
			g.DrawArc(&micArc, cx + S(24.0f), S(269.0f), S(23.0f), S(16.0f), 0.0f, 180.0f);
			DrawTextW(g, L"Microfone", cx + S(60.0f), S(266.0f), S(200.0f), S(24.0f), S(14.5f), Gdiplus::FontStyleBold, Gdiplus::Color(255, 240, 250, 245));

			g.FillRectangle(&greenIcon, cx + S(24.0f), S(390.0f), S(5.0f), S(11.0f));
			g.FillRectangle(&greenIcon, cx + S(32.0f), S(384.0f), S(5.0f), S(17.0f));
			g.FillRectangle(&greenIcon, cx + S(40.0f), S(379.0f), S(5.0f), S(22.0f));
			DrawTextW(g, L"Ganho do Microfone", cx + S(60.0f), S(382.0f), S(220.0f), S(24.0f), S(14.5f), Gdiplus::FontStyleBold, Gdiplus::Color(255, 240, 250, 245));
			DrawGainSlider(g);
			DrawTextW(g, T(L"Ouvir meu microfone", L"Listen to my microphone"), cx + S(26.0f), S(476.0f), S(260.0f), S(22.0f), S(13.0f), Gdiplus::FontStyleRegular, Gdiplus::Color(255, 214, 240, 226));

			DrawTextW(g, L"Atalhos de Teclado (Globais)", cx + S(22.0f), S(530.0f), S(320.0f), S(22.0f), S(14.0f), Gdiplus::FontStyleBold, Gdiplus::Color(255, 240, 250, 245));
			DrawTextW(g, L"Clique em um bot\u00E3o para trocar a tecla", cx + cardW - S(280.0f), S(530.0f), S(258.0f), S(22.0f), S(12.0f), Gdiplus::FontStyleRegular, Gdiplus::Color(255, 146, 148, 158), Gdiplus::StringAlignmentFar);
		}

		DrawEditFrames(g);
		for (const UiButton& b : g_buttons) DrawButtonG(g, b);
		for (UiDropdown* dd : g_visibleDropdowns) DrawDropdownG(g, *dd);
		DrawOpenDropdownMenu(g, ch);

		BitBlt(hdc, pr.left, pr.top, pw, ph, memDC, 0, 0, SRCCOPY);
		SelectObject(memDC, oldBmp);
		DeleteObject(memBmp);
		DeleteDC(memDC);

		EndPaint(hWnd, &ps);
		break;
	}
	case WM_COMMAND:
		// Pasta de gravacao digitada a mao: salva a cada tecla.
		if ((HWND)lParam == g_saveFolder && HIWORD(wParam) == EN_CHANGE) SaveSettings();
		break;
	case WM_EXITSIZEMOVE:
		// Terminou de arrastar/redimensionar a janela principal.
		SaveSettings();
		break;
	case WM_CLOSE:
		// Ultima chance de salvar tudo que foi alterado antes de fechar
		// (o WM_DESTROY tambem salva, por seguranca).
		SaveSettings();
		break;
	case WM_DESTROY:
		SaveSettings();
		StopMicMonitor();
		// Para o grafo da webcam antes do CoUninitialize no fim do wWinMain:
		// deixar a previa viva no encerramento pendurava o processo ao fechar.
		CloseCamPreviewWindow(false);
		// Espera limitada pela thread de aquecimento (sondagem de encoders):
		// ela nao pode continuar rodando durante o desligamento do processo.
		if (g_prewarmThread) {
			WaitForSingleObject(g_prewarmThread, 5000);
			CloseHandle(g_prewarmThread);
			g_prewarmThread = nullptr;
		}
		UnregisterHotKey(hWnd, 1);
		UnregisterHotKey(hWnd, 2);
		UnregisterHotKey(hWnd, 3);
		if (g_trayIconAdded) {
			NOTIFYICONDATAW nid = {};
			nid.cbSize = sizeof(nid);
			nid.hWnd = hWnd;
			nid.uID = 1;
			Shell_NotifyIconW(NIM_DELETE, &nid);
		}
		if (g_ffmpegProcess) TerminateProcess(g_ffmpegProcess, 0);
		if (g_editFont) DeleteObject(g_editFont);
		PostQuitMessage(0);
		break;
	}
	return DefWindowProcW(hWnd, msg, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow) {
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
	CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	Gdiplus::GdiplusStartupInput gdiplusStartupInput;
	Gdiplus::GdiplusStartup(&g_gdiplusToken, &gdiplusStartupInput, nullptr);
	g_hInstance = hInstance;
	LoadSettings();

	WNDCLASSEXW wc = {};
	wc.cbSize = sizeof(wc);
	wc.lpfnWndProc = WndProc;
	wc.hInstance = hInstance;
	wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
	wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
	wc.hIcon = (HICON)LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON),
		IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR);
	wc.hIconSm = (HICON)LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON),
		IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
	wc.lpszClassName = L"LeafFrutiger";
	RegisterClassExW(&wc);

	RECT work = { 0, 0, 1280, 720 };
	SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
	int workW = work.right - work.left;
	int workH = work.bottom - work.top;
	int winW = (std::min)((int)std::round(1220.0f * g_uiScale), workW - 40);
	int winH = (std::min)((int)std::round(650.0f * g_uiScale), workH - 40);
	int winX = work.left + (workW - winW) / 2;
	int winY = work.top + (workH - winH) / 2;

	// Restaura a posicao/tamanho salvos, se a janela ainda estiver visivel
	// em algum monitor conectado (monitor pode ter mudado desde o ultimo uso).
	if (g_winW >= 760 && g_winH >= 480 && g_winX > -32000 && g_winY > -32000) {
		RECT saved = { g_winX, g_winY, g_winX + g_winW, g_winY + g_winH };
		if (MonitorFromRect(&saved, MONITOR_DEFAULTTONULL) != nullptr) {
			winW = std::clamp(g_winW, 760, workW);
			winH = std::clamp(g_winH, 480, workH);
			winX = g_winX;
			winY = g_winY;
		}
	}

	g_main = CreateWindowExW(WS_EX_APPWINDOW, wc.lpszClassName,
		L"Leaf", WS_POPUP | WS_CLIPCHILDREN | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_THICKFRAME,
		winX, winY, winW, winH, nullptr, nullptr, hInstance, nullptr);

	if (!g_main) return 0;
	RegisterAllHotkeys();
	ShowWindow(g_main, g_winMaximized ? SW_SHOWMAXIMIZED : nCmdShow);
	UpdateWindow(g_main);

	MSG msg;
	while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
		TranslateMessage(&msg);
		DispatchMessageW(&msg);
	}
	Gdiplus::GdiplusShutdown(g_gdiplusToken);
	CoUninitialize();
	return (int)msg.wParam;
}





