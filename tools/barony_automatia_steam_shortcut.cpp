#include <windows.h>
#include <shlobj.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;

namespace {

struct Entry {
	std::uint8_t type = 0;
	std::string key;
	std::string stringValue;
	std::uint32_t numberValue = 0;
	std::vector<Entry> children;
};

std::wstring utf8ToWide(const std::string& value) {
	if (value.empty()) {
		return {};
	}
	const int length = MultiByteToWideChar(CP_UTF8, 0, value.data(),
		static_cast<int>(value.size()), nullptr, 0);
	if (length <= 0) {
		return {};
	}
	std::wstring result(static_cast<std::size_t>(length), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, value.data(),
		static_cast<int>(value.size()), result.data(), length);
	return result;
}

std::string wideToUtf8(const std::wstring& value) {
	if (value.empty()) {
		return {};
	}
	const int length = WideCharToMultiByte(CP_UTF8, 0, value.data(),
		static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
	if (length <= 0) {
		return {};
	}
	std::string result(static_cast<std::size_t>(length), '\0');
	WideCharToMultiByte(CP_UTF8, 0, value.data(),
		static_cast<int>(value.size()), result.data(), length, nullptr, nullptr);
	return result;
}

fs::path shortcutLogPath() {
	wchar_t executablePath[MAX_PATH]{};
	const DWORD length = GetModuleFileNameW(nullptr, executablePath, MAX_PATH);
	if (length == 0 || length >= MAX_PATH) {
		return L"barony_automatia_steam_shortcut.log";
	}
	return fs::path(std::wstring(executablePath, length)).parent_path()
		/ L"barony_automatia_steam_shortcut.log";
}

void logShortcutOperation(const std::wstring& message) {
	std::ofstream log(shortcutLogPath(), std::ios::app);
	if (log) {
		log << wideToUtf8(message) << '\n';
	}
}

bool readCString(const std::vector<std::uint8_t>& data, std::size_t& offset,
	std::string& result) {
	const std::size_t start = offset;
	while (offset < data.size() && data[offset] != 0) {
		++offset;
	}
	if (offset >= data.size()) {
		return false;
	}
	result.assign(reinterpret_cast<const char*>(data.data() + start), offset - start);
	++offset;
	return true;
}

bool readMap(const std::vector<std::uint8_t>& data, std::size_t& offset,
	std::vector<Entry>& result) {
	while (offset < data.size()) {
		const std::uint8_t type = data[offset++];
		if (type == 0x08) {
			return true;
		}
		if (type != 0x00 && type != 0x01 && type != 0x02) {
			return false;
		}

		Entry entry;
		entry.type = type;
		if (!readCString(data, offset, entry.key)) {
			return false;
		}
		if (type == 0x00) {
			if (!readMap(data, offset, entry.children)) {
				return false;
			}
		} else if (type == 0x01) {
			if (!readCString(data, offset, entry.stringValue)) {
				return false;
			}
		} else {
			if (offset + 4 > data.size()) {
				return false;
			}
			entry.numberValue = static_cast<std::uint32_t>(data[offset])
				| (static_cast<std::uint32_t>(data[offset + 1]) << 8)
				| (static_cast<std::uint32_t>(data[offset + 2]) << 16)
				| (static_cast<std::uint32_t>(data[offset + 3]) << 24);
			offset += 4;
		}
		result.push_back(std::move(entry));
	}
	return false;
}

void writeCString(std::vector<std::uint8_t>& data, const std::string& value) {
	data.insert(data.end(), value.begin(), value.end());
	data.push_back(0);
}

void writeMap(std::vector<std::uint8_t>& data, const std::vector<Entry>& entries) {
	for (const Entry& entry : entries) {
		data.push_back(entry.type);
		writeCString(data, entry.key);
		if (entry.type == 0x00) {
			writeMap(data, entry.children);
		} else if (entry.type == 0x01) {
			writeCString(data, entry.stringValue);
		} else {
			data.push_back(static_cast<std::uint8_t>(entry.numberValue & 0xff));
			data.push_back(static_cast<std::uint8_t>((entry.numberValue >> 8) & 0xff));
			data.push_back(static_cast<std::uint8_t>((entry.numberValue >> 16) & 0xff));
			data.push_back(static_cast<std::uint8_t>((entry.numberValue >> 24) & 0xff));
		}
	}
	data.push_back(0x08);
}

bool equalKey(const std::string& left, const char* right) {
	if (left.size() != std::char_traits<char>::length(right)) {
		return false;
	}
	for (std::size_t i = 0; i < left.size(); ++i) {
		if (static_cast<char>(std::tolower(static_cast<unsigned char>(left[i])))
			!= static_cast<char>(std::tolower(static_cast<unsigned char>(right[i])))) {
			return false;
		}
	}
	return true;
}

std::string unquote(const std::string& value) {
	if (value.size() >= 2 && value.front() == '"' && value.back() == '"') {
		return value.substr(1, value.size() - 2);
	}
	return value;
}

std::wstring normalizedPath(const std::string& value) {
	std::wstring result = utf8ToWide(unquote(value));
	for (wchar_t& character : result) {
		if (character == L'/') {
			character = L'\\';
		}
		character = static_cast<wchar_t>(std::towlower(character));
	}
	return result;
}

std::wstring readRegistryValue(HKEY root, const wchar_t* subKey,
	const wchar_t* valueName, REGSAM view) {
	HKEY key = nullptr;
	if (RegOpenKeyExW(root, subKey, 0, KEY_QUERY_VALUE | view, &key) != ERROR_SUCCESS) {
		return {};
	}
	DWORD type = 0;
	DWORD byteCount = 0;
	std::wstring result;
	if (RegQueryValueExW(key, valueName, nullptr, &type, nullptr, &byteCount)
		== ERROR_SUCCESS) {
		if (type == REG_SZ || type == REG_EXPAND_SZ) {
			std::vector<wchar_t> buffer(byteCount / sizeof(wchar_t) + 1, L'\0');
			if (RegQueryValueExW(key, valueName, nullptr, &type,
				reinterpret_cast<LPBYTE>(buffer.data()), &byteCount) == ERROR_SUCCESS) {
				result.assign(buffer.data());
				if (type == REG_EXPAND_SZ && !result.empty()) {
					const DWORD expandedLength = ExpandEnvironmentStringsW(
						result.c_str(), nullptr, 0);
					if (expandedLength > 0) {
						std::vector<wchar_t> expanded(expandedLength, L'\0');
						if (ExpandEnvironmentStringsW(result.c_str(), expanded.data(),
							expandedLength) != 0) {
							result.assign(expanded.data());
						}
					}
				}
			}
		} else if (type == REG_DWORD || type == REG_QWORD) {
			std::vector<std::uint8_t> buffer(byteCount);
			if (RegQueryValueExW(key, valueName, nullptr, &type, buffer.data(),
				&byteCount) == ERROR_SUCCESS) {
				std::uint64_t number = 0;
				for (std::size_t i = 0; i < byteCount && i < sizeof(number); ++i) {
					number |= static_cast<std::uint64_t>(buffer[i]) << (i * 8);
				}
				result = std::to_wstring(number);
			}
		}
	}
	RegCloseKey(key);
	return result;
}

bool writeRegistryValue(const wchar_t* subKey, const wchar_t* valueName,
	const std::wstring& value) {
	HKEY key = nullptr;
	if (RegCreateKeyExW(HKEY_CURRENT_USER, subKey, 0, nullptr, 0,
		KEY_SET_VALUE | KEY_QUERY_VALUE | KEY_WOW64_64KEY, nullptr, &key,
		nullptr) != ERROR_SUCCESS) {
		return false;
	}
	const DWORD bytes = static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t));
	const LONG result = RegSetValueExW(key, valueName, 0, REG_SZ,
		reinterpret_cast<const BYTE*>(value.c_str()), bytes);
	RegCloseKey(key);
	return result == ERROR_SUCCESS;
}

void addUniquePath(std::vector<fs::path>& paths, const fs::path& candidate) {
	if (candidate.empty()) {
		return;
	}
	std::error_code error;
	fs::path normalized = fs::absolute(candidate, error);
	if (error) {
		error.clear();
		normalized = candidate;
	}
	normalized = normalized.lexically_normal();
	const std::wstring key = normalizedPath(wideToUtf8(normalized.wstring()));
	for (const fs::path& existing : paths) {
		if (normalizedPath(wideToUtf8(existing.wstring())) == key) {
			return;
		}
	}
	paths.push_back(std::move(normalized));
}

void addSteamRegistryCandidates(std::vector<fs::path>& roots) {
	const REGSAM views[] = { KEY_WOW64_64KEY, KEY_WOW64_32KEY };
	for (const REGSAM view : views) {
		for (const HKEY hive : { HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE }) {
			for (const wchar_t* valueName : { L"SteamPath", L"InstallPath", L"SteamExe" }) {
				std::wstring value = readRegistryValue(hive,
					L"Software\\Valve\\Steam", valueName, view);
				if (value.empty()) {
					continue;
				}
				fs::path path(value);
				if (_wcsicmp(valueName, L"SteamExe") == 0) {
					path = path.parent_path();
				}
				addUniquePath(roots, path);
			}
			for (const wchar_t* uninstallKey : { L"Steam App 2", L"Steam" }) {
				const std::wstring value = readRegistryValue(hive,
					(std::wstring(L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\")
						+ uninstallKey).c_str(), L"InstallLocation", view);
				if (!value.empty()) {
					addUniquePath(roots, fs::path(value));
				}
			}
		}
	}
}

void addEnvironmentSteamCandidates(std::vector<fs::path>& roots) {
	for (const wchar_t* variable : { L"ProgramFiles(x86)", L"ProgramW6432",
		L"ProgramFiles", L"LocalAppData", L"AppData" }) {
		const DWORD required = GetEnvironmentVariableW(variable, nullptr, 0);
		if (required == 0) {
			continue;
		}
		std::vector<wchar_t> buffer(required, L'\0');
		if (GetEnvironmentVariableW(variable, buffer.data(), required) != 0) {
			addUniquePath(roots, fs::path(buffer.data()) / L"Steam");
		}
	}
}

void addRunningSteamCandidates(std::vector<fs::path>& roots) {
	const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if (snapshot == INVALID_HANDLE_VALUE) {
		return;
	}
	PROCESSENTRY32W process{};
	process.dwSize = sizeof(process);
	if (Process32FirstW(snapshot, &process)) {
		do {
			if (_wcsicmp(process.szExeFile, L"steam.exe") != 0) {
				continue;
			}
			const HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,
				FALSE, process.th32ProcessID);
			if (handle == nullptr) {
				continue;
			}
			std::vector<wchar_t> buffer(32768, L'\0');
			DWORD length = static_cast<DWORD>(buffer.size());
			if (QueryFullProcessImageNameW(handle, 0, buffer.data(), &length) != 0) {
				addUniquePath(roots, fs::path(std::wstring(buffer.data(), length)).parent_path());
			}
			CloseHandle(handle);
		} while (Process32NextW(snapshot, &process));
	}
	CloseHandle(snapshot);
}

bool equalAsciiIgnoreCase(const std::string& left, const char* right) {
	if (left.size() != std::char_traits<char>::length(right)) {
		return false;
	}
	for (std::size_t i = 0; i < left.size(); ++i) {
		if (static_cast<char>(std::tolower(static_cast<unsigned char>(left[i])))
			!= static_cast<char>(std::tolower(static_cast<unsigned char>(right[i])))) {
			return false;
		}
	}
	return true;
}

std::vector<std::wstring> libraryPaths(const fs::path& libraryFile) {
	std::ifstream file(libraryFile, std::ios::binary);
	if (!file) {
		return {};
	}
	const std::string text((std::istreambuf_iterator<char>(file)),
		std::istreambuf_iterator<char>());
	std::vector<std::string> tokens;
	for (std::size_t i = 0; i < text.size();) {
		if (text[i] != '"') {
			++i;
			continue;
		}
		++i;
		std::string token;
		bool closed = false;
		while (i < text.size()) {
			const char character = text[i++];
			if (character == '"') {
				closed = true;
				break;
			}
			if (character == '\\' && i < text.size()) {
				token.push_back(text[i++]);
			} else {
				token.push_back(character);
			}
		}
		if (!closed) {
			return {};
		}
		tokens.push_back(std::move(token));
	}
	std::vector<std::wstring> result;
	for (std::size_t i = 0; i + 1 < tokens.size(); ++i) {
		if (equalAsciiIgnoreCase(tokens[i], "path")) {
			result.push_back(utf8ToWide(tokens[++i]));
		}
	}
	return result;
}

struct SteamInstall {
	fs::path steamRoot;
	fs::path vanillaDirectory;
};

bool findBaronyInRoot(const fs::path& steamRoot, SteamInstall& result) {
	const fs::path primary = steamRoot / L"steamapps" / L"common" / L"Barony";
	std::error_code error;
	if (fs::is_regular_file(primary / L"barony.exe", error)) {
		result = { steamRoot, primary };
		return true;
	}
	const fs::path libraryFile = steamRoot / L"steamapps" / L"libraryfolders.vdf";
	for (const std::wstring& libraryPath : libraryPaths(libraryFile)) {
		const fs::path library(libraryPath);
		const fs::path candidate = library / L"steamapps" / L"common" / L"Barony";
		error.clear();
		if (fs::is_regular_file(candidate / L"barony.exe", error)) {
			result = { steamRoot, candidate };
			return true;
		}
	}
	return false;
}

bool locateSteamInstall(SteamInstall& result) {
	std::vector<fs::path> roots;
	addRunningSteamCandidates(roots);
	addSteamRegistryCandidates(roots);
	addEnvironmentSteamCandidates(roots);
	for (const fs::path& root : roots) {
		if (findBaronyInRoot(root, result)) {
			return true;
		}
	}

	// Portable Steam copies and machines with damaged/unregistered Steam
	// installations have no reliable automatic root. Ask only in that case;
	// the selected folder must still be the client root so Steam userdata and
	// shortcuts remain addressable.
	BROWSEINFOW browse{};
	browse.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
	browse.lpszTitle = L"Select the Steam installation folder containing steam.exe";
	PIDLIST_ABSOLUTE item = SHBrowseForFolderW(&browse);
	if (item == nullptr) {
		return false;
	}
	wchar_t selected[MAX_PATH]{};
	const bool selectedPath = SHGetPathFromIDListW(item, selected) != FALSE;
	CoTaskMemFree(item);
	if (!selectedPath) {
		return false;
	}
	const fs::path selectedRoot(selected);
	std::error_code error;
	if (!fs::is_regular_file(selectedRoot / L"steam.exe", error)
		|| !fs::is_directory(selectedRoot / L"userdata", error)) {
		return false;
	}
	return findBaronyInRoot(selectedRoot, result);
}

std::wstring activeSteamUser() {
	for (const REGSAM view : { KEY_WOW64_64KEY, KEY_WOW64_32KEY }) {
		const std::wstring value = readRegistryValue(HKEY_CURRENT_USER,
			L"Software\\Valve\\Steam", L"ActiveUser", view);
		if (!value.empty() && value != L"0") {
			return value;
		}
	}
	return {};
}

const Entry* findEntry(const std::vector<Entry>& entries, const char* key) {
	for (const Entry& entry : entries) {
		if (equalKey(entry.key, key)) {
			return &entry;
		}
	}
	return nullptr;
}

void setString(std::vector<Entry>& entries, const std::string& key,
	const std::string& value) {
	for (Entry& entry : entries) {
		if (entry.key == key) {
			entry.type = 0x01;
			entry.stringValue = value;
			entry.children.clear();
			return;
		}
	}
	Entry entry;
	entry.type = 0x01;
	entry.key = key;
	entry.stringValue = value;
	entries.push_back(std::move(entry));
}

void addNumber(std::vector<Entry>& entries, const std::string& key,
	std::uint32_t value) {
	Entry entry;
	entry.type = 0x02;
	entry.key = key;
	entry.numberValue = value;
	entries.push_back(std::move(entry));
}

void setNumber(std::vector<Entry>& entries, const std::string& key,
	std::uint32_t value) {
	for (Entry& entry : entries) {
		if (entry.key == key) {
			entry.type = 0x02;
			entry.numberValue = value;
			entry.stringValue.clear();
			entry.children.clear();
			return;
		}
	}
	addNumber(entries, key, value);
}

std::uint32_t crc32(const std::string& value) {
	std::uint32_t result = 0xffffffffu;
	for (const unsigned char character : value) {
		result ^= character;
		for (int bit = 0; bit < 8; ++bit) {
			result = (result >> 1) ^ ((result & 1u) ? 0xedb88320u : 0u);
		}
	}
	return ~result;
}

std::uint32_t shortcutAppId(const std::wstring& appName, const std::wstring& exe) {
	return crc32(wideToUtf8(exe) + wideToUtf8(appName)) | 0x80000000u;
}

std::vector<Entry> newShortcut(const std::wstring& appName, const std::wstring& exe,
	const std::wstring& startDir, const std::wstring& launchOptions,
	std::uint32_t appId, const std::wstring& iconPath) {
	std::vector<Entry> result;
	setString(result, "AppName", wideToUtf8(appName));
	setString(result, "exe", "\"" + wideToUtf8(exe) + "\"");
	setString(result, "StartDir", "\"" + wideToUtf8(startDir) + "\"");
	setString(result, "icon", wideToUtf8(iconPath));
	setString(result, "ShortcutPath", "");
	setString(result, "LaunchOptions", wideToUtf8(launchOptions));
	addNumber(result, "appid", appId);
	addNumber(result, "IsHidden", 0);
	addNumber(result, "AllowDesktopConfig", 1);
	addNumber(result, "AllowOverlay", 1);
	addNumber(result, "openvr", 0);
	addNumber(result, "Devkit", 0);
	setString(result, "DevkitGameID", "");
	addNumber(result, "LastPlayTime", 0);
	Entry tags;
	tags.type = 0x00;
	tags.key = "tags";
	result.push_back(std::move(tags));
	return result;
}

bool copyArtworkFile(const fs::path& source, const fs::path& destination);

bool copyArtwork(const fs::path& shortcutsPath, std::uint32_t appId,
	const fs::path& artworkDirectory, const std::wstring& appName) {
	// Normal Automatia keeps its authored portrait/hero/icon set. VR and the
	// editor intentionally use a distinct function badge for all of Steam's
	// grid slots so the three non-Steam entries are identifiable at a glance.
	const bool vr = appName == L"Barony Automatia VR";
	const bool editor = appName == L"Barony Automatia Editor";
	const fs::path variantBadge = artworkDirectory /
		(vr ? L"barony_automatia_vr_badge.png" : L"barony_automatia_editor_badge.png");
	const fs::path portraitSource = (vr || editor)
		? variantBadge : artworkDirectory / L"barony_automatia_portrait.png";
	const fs::path heroSource = (vr || editor)
		? variantBadge : artworkDirectory / L"barony_automatia_hero.png";
	const fs::path iconSource = (vr || editor)
		? variantBadge : artworkDirectory / L"barony_automatia_icon.png";
	std::error_code error;
	if (!fs::is_regular_file(portraitSource, error)
		|| !fs::is_regular_file(heroSource, error)
		|| !fs::is_regular_file(iconSource, error)) {
		return false;
	}
	const fs::path grid = shortcutsPath.parent_path() / L"grid";
	fs::create_directories(grid, error);
	if (error) {
		return false;
	}
	const auto copyArtworkNames = [&](const std::wstring& appIdText) {
		const fs::path portraitDestination = grid / (appIdText + L"p.png");
		const fs::path heroDestination = grid / (appIdText + L"_hero.png");
		const fs::path iconDestination = grid / (appIdText + L"_icon.png");
		const fs::path logoDestination = grid / (appIdText + L"_logo.png");
		return copyArtworkFile(portraitSource, portraitDestination)
			&& copyArtworkFile(heroSource, heroDestination)
			&& copyArtworkFile(iconSource, iconDestination)
			&& copyArtworkFile(iconSource, logoDestination);
	};
	// Steam's shortcut record stores this as a 32-bit value. Steam clients have
	// used both the signed and unsigned text forms when looking up grid images,
	// so write both names for the same shortcut ID.
	return copyArtworkNames(std::to_wstring(appId))
		&& copyArtworkNames(std::to_wstring(static_cast<std::int32_t>(appId)));
}

fs::path findShortcutsFile(const fs::path& steamRoot) {
	const fs::path userdata = steamRoot / L"userdata";
	std::error_code error;

	// Steam records the account currently signed into this Windows profile as
	// the account ID used for its userdata directory. Prefer it so a
	// multi-account machine never receives Automatia shortcuts in whichever
	// profile happened to modify localconfig.vdf most recently.
	const std::wstring activeUser = activeSteamUser();
	if (!activeUser.empty()) {
		const fs::path activeConfig = userdata / activeUser / L"config";
		if (fs::is_directory(activeConfig, error)) {
			const fs::path activeShortcuts = activeConfig / L"shortcuts.vdf";
			logShortcutOperation(L"Using Steam ActiveUser profile "
				+ activeUser + L".");
			return activeShortcuts;
		}
		error.clear();
	}

	fs::path best;
	fs::file_time_type bestTime{};
	bool haveBestTime = false;
	if (!fs::is_directory(userdata, error)) {
		return {};
	}

	for (const fs::directory_entry& user : fs::directory_iterator(userdata, error)) {
		if (error || !user.is_directory(error)) {
			continue;
		}
		const std::wstring name = user.path().filename().wstring();
		if (name.empty() || !std::all_of(name.begin(), name.end(),
			[](wchar_t character) { return character >= L'0' && character <= L'9'; })) {
			continue;
		}
		const fs::path config = user.path() / L"config";
		if (!fs::is_directory(config, error)) {
			continue;
		}
		const fs::path shortcuts = config / L"shortcuts.vdf";
		fs::file_time_type time{};
		if (fs::exists(shortcuts, error)) {
			time = fs::last_write_time(shortcuts, error);
		} else {
			const fs::path localConfig = config / L"localconfig.vdf";
			time = fs::last_write_time(localConfig, error);
		}
		if (!error && (!haveBestTime || time > bestTime)) {
			best = shortcuts;
			bestTime = time;
			haveBestTime = true;
		}
		error.clear();
	}
	return best;
}

bool steamIsRunning() {
	const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if (snapshot == INVALID_HANDLE_VALUE) {
		return false;
	}
	PROCESSENTRY32W process{};
	process.dwSize = sizeof(process);
	bool result = false;
	if (Process32FirstW(snapshot, &process)) {
		do {
			if (_wcsicmp(process.szExeFile, L"steam.exe") == 0) {
				result = true;
				break;
			}
		} while (Process32NextW(snapshot, &process));
	}
	CloseHandle(snapshot);
	return result;
}

bool readFile(const fs::path& path, std::vector<std::uint8_t>& data) {
	std::ifstream file(path, std::ios::binary);
	if (!file) {
		return false;
	}
	file.seekg(0, std::ios::end);
	const std::streamoff size = file.tellg();
	if (size < 0) {
		return false;
	}
	file.seekg(0, std::ios::beg);
	data.resize(static_cast<std::size_t>(size));
	return data.empty() || static_cast<bool>(file.read(
		reinterpret_cast<char*>(data.data()), size));
}

bool writeFile(const fs::path& path, const std::vector<std::uint8_t>& data) {
	const fs::path temporary = path.wstring() + L".automatia-tmp";
	{
		std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
		if (!file) {
			return false;
		}
		file.write(reinterpret_cast<const char*>(data.data()),
			static_cast<std::streamsize>(data.size()));
		if (!file) {
			return false;
		}
	}
	return MoveFileExW(temporary.c_str(), path.c_str(),
		MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

bool backupIfNeeded(const fs::path& path) {
	if (!fs::exists(path)) {
		return true;
	}
	const fs::path backup = path.wstring() + L".automatia-original";
	if (fs::exists(backup)) {
		return true;
	}
	return CopyFileW(path.c_str(), backup.c_str(), TRUE) != 0;
}

bool addShortcut(const fs::path& shortcutsPath, const std::wstring& appName,
	const std::wstring& exe, const std::wstring& startDir,
	const fs::path& artworkDirectory, const std::wstring& launchOptions) {
	std::vector<std::uint8_t> data;
	std::vector<Entry> root;
	if (fs::exists(shortcutsPath)) {
		if (!readFile(shortcutsPath, data)) {
			return false;
		}
		std::size_t offset = 0;
		if (!data.empty() && !readMap(data, offset, root)) {
			// Never replace a profile's shortcuts file when its binary VDF cannot
			// be parsed. Steam owns this file, and retaining the original is safer
			// than attempting to recover it from a partial interpretation.
			return false;
		}
	}
	if (!backupIfNeeded(shortcutsPath)) {
		return false;
	}

	Entry* shortcuts = nullptr;
	for (Entry& entry : root) {
		if (equalKey(entry.key, "shortcuts") && entry.type == 0x00) {
			shortcuts = &entry;
			break;
		}
	}
	if (!shortcuts) {
		Entry entry;
		entry.type = 0x00;
		entry.key = "shortcuts";
		root.push_back(std::move(entry));
		shortcuts = &root.back();
	}

	const std::uint32_t appId = shortcutAppId(appName, exe);
	const fs::path gridIcon = shortcutsPath.parent_path() / L"grid"
		/ (std::to_wstring(static_cast<std::int32_t>(appId)) + L"_icon.png");
	const std::wstring gridIconPath = gridIcon.wstring();
	Entry* existing = nullptr;
	for (Entry& shortcut : shortcuts->children) {
		if (shortcut.type != 0x00) {
			continue;
		}
		const Entry* name = findEntry(shortcut.children, "AppName");
		// Shortcut names are the stable identity. Normal and VR intentionally
		// share barony.exe but must remain separate Steam Library entries.
		if (name && utf8ToWide(name->stringValue) == appName) {
			existing = &shortcut;
			break;
		}
	}
	if (!existing) {
		Entry shortcut;
		shortcut.type = 0x00;
		std::uint32_t nextIndex = 0;
		for (const Entry& child : shortcuts->children) {
			try {
				nextIndex = (std::max)(nextIndex,
					static_cast<std::uint32_t>(std::stoul(child.key) + 1));
			} catch (...) {
			}
		}
		shortcut.key = std::to_string(nextIndex);
		shortcut.children = newShortcut(
			appName, exe, startDir, launchOptions, appId, gridIconPath);
		shortcuts->children.push_back(std::move(shortcut));
	} else {
		setString(existing->children, "AppName", wideToUtf8(appName));
		setString(existing->children, "exe", "\"" + wideToUtf8(exe) + "\"");
		setString(existing->children, "StartDir", "\"" + wideToUtf8(startDir) + "\"");
		setString(existing->children, "icon", wideToUtf8(gridIconPath));
		setString(existing->children, "LaunchOptions", wideToUtf8(launchOptions));
		setNumber(existing->children, "appid", appId);
	}

	std::vector<std::uint8_t> output;
	writeMap(output, root);
	if (!writeFile(shortcutsPath, output)) {
		return false;
	}
	if (!copyArtwork(shortcutsPath, appId, artworkDirectory, appName)) {
		MessageBoxW(nullptr,
			L"The Automatia Steam shortcut was added, but its artwork could not be copied. "
			L"You can set custom artwork in Steam.",
			L"Barony Automatia Steam artwork", MB_OK | MB_ICONWARNING);
	}
	return true;
}

bool removeShortcut(const fs::path& shortcutsPath, const std::wstring& appName,
	const std::wstring& exe) {
	if (!fs::exists(shortcutsPath)) {
		return true;
	}
	std::vector<std::uint8_t> data;
	if (!readFile(shortcutsPath, data)) {
		return false;
	}
	std::size_t offset = 0;
	std::vector<Entry> root;
	if (!readMap(data, offset, root)) {
		return false;
	}
	bool changed = false;
	for (Entry& entry : root) {
		if (entry.type != 0x00 || !equalKey(entry.key, "shortcuts")) {
			continue;
		}
		const auto oldSize = entry.children.size();
		entry.children.erase(std::remove_if(entry.children.begin(), entry.children.end(),
			[&](const Entry& shortcut) {
				if (shortcut.type != 0x00) {
					return false;
				}
				const Entry* name = findEntry(shortcut.children, "AppName");
				return name && utf8ToWide(name->stringValue) == appName;
			}), entry.children.end());
		changed = changed || oldSize != entry.children.size();
	}
	if (!changed) {
		return true;
	}
	std::vector<std::uint8_t> output;
	writeMap(output, root);
	return writeFile(shortcutsPath, output);
}

bool copyArtworkFile(const fs::path& source, const fs::path& destination) {
	const fs::path temporary = destination.wstring() + L".automatia-tmp";
	DeleteFileW(temporary.c_str());
	if (!CopyFileW(source.c_str(), temporary.c_str(), FALSE)) {
		return false;
	}
	if (MoveFileExW(temporary.c_str(), destination.c_str(),
		MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == 0) {
		DeleteFileW(temporary.c_str());
		return false;
	}
	return true;
}

int fail(const std::wstring& message) {
	logShortcutOperation(L"ERROR: " + message);
	MessageBoxW(nullptr, message.c_str(), L"Barony Automatia Steam shortcut",
		MB_OK | MB_ICONERROR);
	return 1;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
	logShortcutOperation(L"Starting Steam shortcut operation.");
	const bool locating = argc == 2 && wcscmp(argv[1], L"--locate") == 0;
	const bool checkingStopped = argc == 2 && wcscmp(argv[1], L"--check-stopped") == 0;
	const bool adding = (argc == 7 || argc == 8) && wcscmp(argv[1], L"--add") == 0;
	const bool removing = argc == 6 && wcscmp(argv[1], L"--remove") == 0;
	if (checkingStopped) {
		if (steamIsRunning()) {
			return fail(L"Please exit Steam completely, then choose Retry in the Automatia installer.");
		}
		logShortcutOperation(L"Steam is not running.");
		return 0;
	}
	if (locating) {
		SteamInstall install;
		if (!locateSteamInstall(install)) {
			return fail(L"Steam is installed, but a Steam library containing Barony.exe could not be located. "
				L"Install Barony through Steam, or start Steam once so its library can be discovered.");
		}
		if (!writeRegistryValue(L"Software\\Automatia\\Barony Steam Install",
			L"SteamRoot", install.steamRoot.wstring())
			|| !writeRegistryValue(L"Software\\Automatia\\Barony Steam Install",
				L"VanillaInstallDir", install.vanillaDirectory.wstring())) {
			return fail(L"Barony was located, but the installer could not save its Steam path. "
				L"Run the installer for the same Windows user that owns the Steam installation.");
		}
		logShortcutOperation(L"Located Steam root: " + install.steamRoot.wstring());
		logShortcutOperation(L"Located vanilla Barony: " + install.vanillaDirectory.wstring());
		return 0;
	}
	if (!adding && !removing) {
		return fail(L"Usage: --locate, --check-stopped, --add <Steam folder> <name> <exe> <start folder> <artwork folder> [launch options], or --remove <Steam folder> <name> <exe> <start folder>");
	}
	if (steamIsRunning()) {
		return fail(L"Please exit Steam completely, then run the Automatia installer again.");
	}
	logShortcutOperation(L"Steam is not running; shortcut file can be updated safely.");
	fs::path steamRoot = argv[2];
	fs::path shortcutsPath = findShortcutsFile(steamRoot);
	if (shortcutsPath.empty()) {
		SteamInstall install;
		if (locateSteamInstall(install)) {
			steamRoot = install.steamRoot;
			shortcutsPath = findShortcutsFile(steamRoot);
		}
	}
	if (shortcutsPath.empty()) {
		return fail(L"Could not locate a Steam user profile for the Automatia shortcut.");
	}
	logShortcutOperation(L"Selected Steam root: " + steamRoot.wstring());
	logShortcutOperation(L"Selected Steam shortcut file: " + shortcutsPath.wstring());
	const bool success = adding
		? addShortcut(
			shortcutsPath,
			argv[3],
			argv[4],
			argv[5],
			argv[6],
			argc == 8 ? argv[7] : L"")
		: removeShortcut(shortcutsPath, argv[3], argv[4]);
	if (!success) {
		return fail(L"Steam's shortcut file could not be updated.");
	}
	logShortcutOperation(L"Steam shortcut operation completed successfully.");
	return 0;
}
