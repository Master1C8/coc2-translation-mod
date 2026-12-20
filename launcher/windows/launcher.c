#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define _WIN32_WINNT 0x0602

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winhttp.h>
#include <commdlg.h>
#include <shlobj.h>
#include <tlhelp32.h>
#include <objbase.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define APP_TITLE L"__PRODUCT_NAME_C__"
#define GAME_TITLE L"__GAME_TITLE_C__"
#define GAME_EXECUTABLE L"__WINDOWS_EXECUTABLE_C__"
#define SERVICE_DATA_DIRECTORY L"__DATA_DIRECTORY_WINDOWS_C__"
#define SOURCE_LABEL "__GAME_ID_C__-translator.bundle.js"
#define GAME_ID_W L"__GAME_ID_C__"
#define TARGET_TITLE_HINT "__DEBUG_TARGET_TITLE_C__"
#define TARGET_URL_HINT "__DEBUG_TARGET_URL_C__"
#define TARGET_TITLE_HINT_W L"__DEBUG_TARGET_TITLE_C__"
#define TARGET_URL_HINT_W L"__DEBUG_TARGET_URL_C__"
#define RESELECT_MARKER L".reselect-game-executable"
#define APP_ID __STEAM_APP_ID__
#define APP_VERSION L"__VERSION__"
#define PATH_CAP 32768
#define HTTP_CAP (8 * 1024 * 1024)
#define DIRECT_GAME_START_TIMEOUT_MS 10000
#define STEAM_GAME_START_TIMEOUT_MS 120000

static HANDLE g_service_process = NULL;
static HINTERNET g_http_session = NULL;

static BOOL path_join(WCHAR *out, size_t cap, const WCHAR *left, const WCHAR *right)
{
    size_t length = wcslen(left);
    const WCHAR *separator = length && left[length - 1] != L'\\' && left[length - 1] != L'/' ? L"\\" : L"";
    return _snwprintf(out, cap, L"%ls%ls%ls", left, separator, right) >= 0;
}

static BOOL file_exists(const WCHAR *path)
{
    DWORD attributes = GetFileAttributesW(path);
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

static BOOL dir_exists(const WCHAR *path)
{
    DWORD attributes = GetFileAttributesW(path);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
}

static void parent_dir(const WCHAR *path, WCHAR *out)
{
    WCHAR *slash;
    wcsncpy(out, path, PATH_CAP - 1);
    out[PATH_CAP - 1] = L'\0';
    slash = wcsrchr(out, L'\\');
    if (slash) *slash = L'\0';
}

static void show_error(const WCHAR *message)
{
    MessageBoxW(NULL, message, APP_TITLE, MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
}

static BOOL ensure_directory(const WCHAR *path)
{
    int result = SHCreateDirectoryExW(NULL, path, NULL);
    return result == ERROR_SUCCESS || result == ERROR_ALREADY_EXISTS || dir_exists(path);
}

static char *read_file_utf8(const WCHAR *path, DWORD *size_out)
{
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    LARGE_INTEGER size;
    DWORD read_count = 0;
    char *buffer;
    if (file == INVALID_HANDLE_VALUE) return NULL;
    if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 || size.QuadPart > HTTP_CAP) {
        CloseHandle(file);
        return NULL;
    }
    buffer = (char *)malloc((size_t)size.QuadPart + 1);
    if (!buffer) {
        CloseHandle(file);
        return NULL;
    }
    if (!ReadFile(file, buffer, (DWORD)size.QuadPart, &read_count, NULL)) {
        free(buffer);
        CloseHandle(file);
        return NULL;
    }
    CloseHandle(file);
    buffer[read_count] = '\0';
    if (size_out) *size_out = read_count;
    return buffer;
}

static BOOL utf8_to_wide(const char *input, WCHAR *output, size_t cap)
{
    return MultiByteToWideChar(CP_UTF8, 0, input, -1, output, (int)cap) > 0;
}

static BOOL wide_to_utf8(const WCHAR *input, char *output, size_t cap)
{
    return WideCharToMultiByte(CP_UTF8, 0, input, -1, output, (int)cap, NULL, NULL) > 0;
}

static BOOL quoted_value_after(const char *start, const char *key, char *out, size_t cap)
{
    const char *cursor = strstr(start, key);
    const char *quote;
    const char *end;
    size_t length;
    if (!cursor) return FALSE;
    cursor += strlen(key);
    quote = strchr(cursor, '"');
    if (!quote) return FALSE;
    end = strchr(quote + 1, '"');
    if (!end) return FALSE;
    length = (size_t)(end - quote - 1);
    if (!length || length >= cap) return FALSE;
    memcpy(out, quote + 1, length);
    out[length] = '\0';
    return TRUE;
}

static BOOL steam_root(WCHAR *result)
{
    HKEY key;
    DWORD type = 0;
    DWORD bytes = PATH_CAP * sizeof(WCHAR);
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", 0, KEY_READ, &key) != ERROR_SUCCESS)
        return FALSE;
    if (RegQueryValueExW(key, L"SteamPath", NULL, &type, (BYTE *)result, &bytes) != ERROR_SUCCESS
        || (type != REG_SZ && type != REG_EXPAND_SZ)) {
        RegCloseKey(key);
        return FALSE;
    }
    RegCloseKey(key);
    for (WCHAR *cursor = result; *cursor; cursor++) if (*cursor == L'/') *cursor = L'\\';
    return dir_exists(result);
}

static char *read_small_file(const WCHAR *path)
{
    DWORD size = 0;
    return read_file_utf8(path, &size);
}

static BOOL game_from_library(const WCHAR *library, WCHAR *result)
{
    WCHAR manifest[PATH_CAP];
    WCHAR common[PATH_CAP];
    WCHAR game_dir[PATH_CAP];
    WCHAR candidate[PATH_CAP];
    char install_utf8[1024];
    WCHAR install_name[1024];
    char *contents;
    _snwprintf(manifest, PATH_CAP, L"%ls\\steamapps\\appmanifest_%u.acf", library, (unsigned int)APP_ID);
    contents = read_small_file(manifest);
    if (!contents) return FALSE;
    if (!quoted_value_after(contents, "\"installdir\"", install_utf8, sizeof(install_utf8))
        || !utf8_to_wide(install_utf8, install_name, sizeof(install_name) / sizeof(install_name[0]))) {
        free(contents);
        return FALSE;
    }
    free(contents);
    path_join(common, PATH_CAP, library, L"steamapps\\common");
    path_join(game_dir, PATH_CAP, common, install_name);
    path_join(candidate, PATH_CAP, game_dir, GAME_EXECUTABLE);
    if (!file_exists(candidate)) return FALSE;
    wcsncpy(result, candidate, PATH_CAP - 1);
    result[PATH_CAP - 1] = L'\0';
    return TRUE;
}

static BOOL find_steam_game(WCHAR *game_path, WCHAR *steam_path)
{
    WCHAR root[PATH_CAP];
    WCHAR libraries[PATH_CAP];
    char *contents;
    const char *cursor;
    if (!steam_root(root)) return FALSE;
    path_join(steam_path, PATH_CAP, root, L"steam.exe");
    if (!file_exists(steam_path)) return FALSE;
    if (game_from_library(root, game_path)) return TRUE;
    path_join(libraries, PATH_CAP, root, L"steamapps\\libraryfolders.vdf");
    contents = read_small_file(libraries);
    if (!contents) return FALSE;
    cursor = contents;
    while ((cursor = strstr(cursor, "\"path\"")) != NULL) {
        char library_utf8[PATH_CAP];
        WCHAR library[PATH_CAP];
        if (quoted_value_after(cursor + strlen("\"path\""), "", library_utf8, sizeof(library_utf8))
            && utf8_to_wide(library_utf8, library, PATH_CAP)) {
            WCHAR *src = library;
            WCHAR *dst = library;
            while (*src) {
                if (src[0] == L'\\' && src[1] == L'\\') src++;
                *dst++ = *src++;
            }
            *dst = L'\0';
            if (game_from_library(library, game_path)) {
                free(contents);
                return TRUE;
            }
        }
        cursor += strlen("\"path\"");
    }
    free(contents);
    return FALSE;
}

static BOOL find_steam_executable(WCHAR *steam_path)
{
    WCHAR root[PATH_CAP];
    if (!steam_root(root)) return FALSE;
    path_join(steam_path, PATH_CAP, root, L"steam.exe");
    return file_exists(steam_path);
}

static void game_registry_key(WCHAR *result, size_t cap)
{
    _snwprintf(result, cap, L"Software\\VN Revival\\Translator Paths\\%ls", GAME_ID_W);
}

static BOOL load_saved_game_path(WCHAR *result)
{
    HKEY key;
    WCHAR key_path[1024];
    DWORD type = 0;
    DWORD bytes = PATH_CAP * sizeof(WCHAR);
    game_registry_key(key_path, sizeof(key_path) / sizeof(key_path[0]));
    if (RegOpenKeyExW(HKEY_CURRENT_USER, key_path, 0, KEY_READ, &key) != ERROR_SUCCESS) return FALSE;
    if (RegQueryValueExW(key, L"Executable", NULL, &type, (BYTE *)result, &bytes) != ERROR_SUCCESS || type != REG_SZ) {
        RegCloseKey(key);
        return FALSE;
    }
    RegCloseKey(key);
    return file_exists(result);
}

static void save_game_path(const WCHAR *path)
{
    HKEY key;
    WCHAR key_path[1024];
    DWORD disposition;
    game_registry_key(key_path, sizeof(key_path) / sizeof(key_path[0]));
    if (RegCreateKeyExW(HKEY_CURRENT_USER, key_path, 0, NULL, 0, KEY_WRITE, NULL, &key, &disposition) == ERROR_SUCCESS) {
        RegSetValueExW(key, L"Executable", 0, REG_SZ, (const BYTE *)path, (DWORD)((wcslen(path) + 1) * sizeof(WCHAR)));
        RegCloseKey(key);
    }
}

static BOOL choose_game_executable(WCHAR *result)
{
    OPENFILENAMEW dialog;
    WCHAR title[1024];
    ZeroMemory(&dialog, sizeof(dialog));
    result[0] = L'\0';
    _snwprintf(title, sizeof(title) / sizeof(title[0]), L"Locate the Windows executable for %ls", GAME_TITLE);
    dialog.lStructSize = sizeof(dialog);
    dialog.lpstrFilter = L"Windows executable (*.exe)\0*.exe\0All files\0*.*\0\0";
    dialog.lpstrFile = result;
    dialog.nMaxFile = PATH_CAP;
    dialog.lpstrTitle = title;
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&dialog) || !file_exists(result)) return FALSE;
    {
        const WCHAR *extension = wcsrchr(result, L'.');
        return extension && _wcsicmp(extension, L".exe") == 0;
    }
}

static BOOL consume_reselect_marker(void)
{
    WCHAR local_app_data[PATH_CAP], data_dir[PATH_CAP], marker[PATH_CAP];
    if (SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, SHGFP_TYPE_CURRENT, local_app_data) != S_OK) return FALSE;
    path_join(data_dir, PATH_CAP, local_app_data, SERVICE_DATA_DIRECTORY);
    path_join(marker, PATH_CAP, data_dir, RESELECT_MARKER);
    if (!file_exists(marker)) return FALSE;
    DeleteFileW(marker);
    return TRUE;
}

static BOOL process_running(const WCHAR *filename)
{
    PROCESSENTRY32W entry;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    BOOL found = FALSE;
    if (snapshot == INVALID_HANDLE_VALUE) return FALSE;
    ZeroMemory(&entry, sizeof(entry));
    entry.dwSize = sizeof(entry);
    if (Process32FirstW(snapshot, &entry)) {
        do {
            if (_wcsicmp(entry.szExeFile, filename) == 0) {
                found = TRUE;
                break;
            }
        } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return found;
}

static BOOL wait_for_process(const WCHAR *filename, DWORD timeout_ms)
{
    DWORD start = GetTickCount();
    while (GetTickCount() - start < timeout_ms) {
        if (process_running(filename)) return TRUE;
        Sleep(250);
    }
    return FALSE;
}

static BOOL is_steam_library_game_path(const WCHAR *path)
{
    static const WCHAR marker[] = L"\\steamapps\\common\\";
    const size_t marker_length = (sizeof(marker) / sizeof(marker[0])) - 1;
    for (const WCHAR *cursor = path; *cursor; cursor++) {
        if (_wcsnicmp(cursor, marker, marker_length) == 0) return TRUE;
    }
    return FALSE;
}

static USHORT free_loopback_port(USHORT start, USHORT end)
{
    SOCKET socket_handle;
    struct sockaddr_in address;
    for (USHORT port = start; port <= end; port++) {
        socket_handle = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (socket_handle == INVALID_SOCKET) return 0;
        ZeroMemory(&address, sizeof(address));
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = htons(port);
        if (bind(socket_handle, (struct sockaddr *)&address, sizeof(address)) == 0) {
            closesocket(socket_handle);
            return port;
        }
        closesocket(socket_handle);
    }
    return 0;
}

static BOOL wait_for_port(USHORT port, DWORD timeout_ms)
{
    DWORD start = GetTickCount();
    while (GetTickCount() - start < timeout_ms) {
        SOCKET socket_handle = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        struct sockaddr_in address;
        if (socket_handle != INVALID_SOCKET) {
            ZeroMemory(&address, sizeof(address));
            address.sin_family = AF_INET;
            address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            address.sin_port = htons(port);
            if (connect(socket_handle, (struct sockaddr *)&address, sizeof(address)) == 0) {
                closesocket(socket_handle);
                return TRUE;
            }
            closesocket(socket_handle);
        }
        Sleep(100);
    }
    return FALSE;
}

static BOOL make_token(WCHAR *wide_token, size_t cap, char *utf8_token, size_t utf8_cap)
{
    GUID guid;
    if (CoCreateGuid(&guid) != S_OK) return FALSE;
    if (_snwprintf(
            wide_token,
            cap,
            L"%08lX%04X%04X%02X%02X%02X%02X%02X%02X%02X%02X",
            guid.Data1, guid.Data2, guid.Data3,
            guid.Data4[0], guid.Data4[1], guid.Data4[2], guid.Data4[3],
            guid.Data4[4], guid.Data4[5], guid.Data4[6], guid.Data4[7]) < 0)
        return FALSE;
    return wide_to_utf8(wide_token, utf8_token, utf8_cap);
}

static BOOL start_hidden_process(const WCHAR *command, const WCHAR *working_dir, HANDLE log_file, PROCESS_INFORMATION *process)
{
    SECURITY_ATTRIBUTES security;
    STARTUPINFOW startup;
    WCHAR *mutable_command = _wcsdup(command);
    HANDLE input_handle = INVALID_HANDLE_VALUE;
    BOOL inherit_handles = FALSE;
    BOOL result;
    if (!mutable_command) return FALSE;
    ZeroMemory(&startup, sizeof(startup));
    ZeroMemory(process, sizeof(*process));
    startup.cb = sizeof(startup);
    if (log_file && log_file != INVALID_HANDLE_VALUE) {
        ZeroMemory(&security, sizeof(security));
        security.nLength = sizeof(security);
        security.bInheritHandle = TRUE;
        input_handle = CreateFileW(
            L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
            &security, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (input_handle == INVALID_HANDLE_VALUE) {
            free(mutable_command);
            return FALSE;
        }
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdOutput = log_file;
        startup.hStdError = log_file;
        startup.hStdInput = input_handle;
        inherit_handles = TRUE;
    }
    result = CreateProcessW(
        NULL, mutable_command, NULL, NULL, inherit_handles,
        CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT,
        NULL, working_dir, &startup, process);
    if (input_handle != INVALID_HANDLE_VALUE) CloseHandle(input_handle);
    free(mutable_command);
    return result;
}

static BOOL start_local_service(
    const WCHAR *resources,
    USHORT port,
    USHORT debug_port,
    const WCHAR *token,
    WCHAR *base_url,
    size_t base_url_cap)
{
    WCHAR python[PATH_CAP], service[PATH_CAP];
    WCHAR local_app_data[PATH_CAP], data_dir[PATH_CAP], log_path[PATH_CAP];
    WCHAR command[PATH_CAP * 4];
    SECURITY_ATTRIBUTES security;
    HANDLE log_file;
    PROCESS_INFORMATION process;
    path_join(python, PATH_CAP, resources, L"python\\python.exe");
    path_join(service, PATH_CAP, resources, L"local_service.py");
    if (!file_exists(python) || !file_exists(service)) return FALSE;
    if (SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA | CSIDL_FLAG_CREATE, NULL, SHGFP_TYPE_CURRENT, local_app_data) != S_OK)
        return FALSE;
    path_join(data_dir, PATH_CAP, local_app_data, SERVICE_DATA_DIRECTORY);
    if (!ensure_directory(data_dir)) return FALSE;
    path_join(log_path, PATH_CAP, data_dir, L"local-service.log");
    ZeroMemory(&security, sizeof(security));
    security.nLength = sizeof(security);
    security.bInheritHandle = TRUE;
    log_file = CreateFileW(
        log_path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
        &security, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    _snwprintf(
        command,
        sizeof(command) / sizeof(command[0]),
        L"\"%ls\" -s \"%ls\" --port %u --token %ls --data-dir \"%ls\" --credential-id %ls "
        L"--cdp-port %u --target-title-hint \"%ls\" --target-url-hint \"%ls\"",
        python, service, (unsigned int)port, token, data_dir, GAME_ID_W,
        (unsigned int)debug_port, TARGET_TITLE_HINT_W, TARGET_URL_HINT_W);
    if (!start_hidden_process(command, resources, log_file, &process)) {
        if (log_file != INVALID_HANDLE_VALUE) CloseHandle(log_file);
        return FALSE;
    }
    if (log_file != INVALID_HANDLE_VALUE) CloseHandle(log_file);
    CloseHandle(process.hThread);
    g_service_process = process.hProcess;
    if (!wait_for_port(port, 15000)) {
        TerminateProcess(g_service_process, 1);
        CloseHandle(g_service_process);
        g_service_process = NULL;
        return FALSE;
    }
    _snwprintf(base_url, base_url_cap, L"http://127.0.0.1:%u", (unsigned int)port);
    return TRUE;
}

// Avoid a blank or unresponsive Electron window on the Parallels virtual display.
static const WCHAR *rendering_options(void)
{
    DISPLAY_DEVICEW adapter;
    for (DWORD index = 0; ; ++index) {
        ZeroMemory(&adapter, sizeof(adapter));
        adapter.cb = sizeof(adapter);
        if (!EnumDisplayDevicesW(NULL, index, &adapter, 0)) break;
        if ((adapter.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) &&
            wcsstr(adapter.DeviceString, L"Parallels Display Adapter")) {
            return L" --disable-gpu";
        }
    }
    return L"";
}

static BOOL launch_game(const WCHAR *steam_path, const WCHAR *game_path, const WCHAR *process_name, USHORT debug_port)
{
    WCHAR steam_command[PATH_CAP * 2];
    WCHAR game_command[PATH_CAP * 2];
    WCHAR game_dir[PATH_CAP];
    PROCESS_INFORMATION process;
    if (steam_path[0] && file_exists(steam_path)) {
        _snwprintf(
            steam_command,
            sizeof(steam_command) / sizeof(steam_command[0]),
            L"\"%ls\" -applaunch %lu \"--remote-debugging-address=127.0.0.1\" \"--remote-debugging-port=%u\"%ls",
            steam_path, (unsigned long)APP_ID, (unsigned int)debug_port, rendering_options());
        parent_dir(steam_path, game_dir);
        if (start_hidden_process(steam_command, game_dir, NULL, &process)) {
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
            return wait_for_process(process_name, STEAM_GAME_START_TIMEOUT_MS);
        }
        return FALSE;
    }
    parent_dir(game_path, game_dir);
    _snwprintf(
        game_command,
        sizeof(game_command) / sizeof(game_command[0]),
        L"\"%ls\" --remote-debugging-address=127.0.0.1 --remote-debugging-port=%u%ls",
        game_path, (unsigned int)debug_port, rendering_options());
    if (!start_hidden_process(game_command, game_dir, NULL, &process)) return FALSE;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return wait_for_process(process_name, DIRECT_GAME_START_TIMEOUT_MS);
}

static char *http_get_local(USHORT port, const WCHAR *path)
{
    HINTERNET connection = NULL, request = NULL;
    DWORD available = 0, read_count = 0;
    size_t length = 0, capacity = 8192;
    char *buffer = NULL;
    connection = WinHttpConnect(g_http_session, L"127.0.0.1", port, 0);
    if (!connection) goto cleanup;
    request = WinHttpOpenRequest(connection, L"GET", path, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0);
    if (!request || !WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, NULL, 0, 0, 0)
        || !WinHttpReceiveResponse(request, NULL)) goto cleanup;
    buffer = (char *)malloc(capacity);
    if (!buffer) goto cleanup;
    while (WinHttpQueryDataAvailable(request, &available) && available) {
        if (length + available + 1 > HTTP_CAP) { free(buffer); buffer = NULL; goto cleanup; }
        if (length + available + 1 > capacity) {
            while (length + available + 1 > capacity) capacity *= 2;
            char *grown = (char *)realloc(buffer, capacity);
            if (!grown) { free(buffer); buffer = NULL; goto cleanup; }
            buffer = grown;
        }
        if (!WinHttpReadData(request, buffer + length, available, &read_count)) { free(buffer); buffer = NULL; goto cleanup; }
        length += read_count;
    }
    if (buffer) buffer[length] = '\0';
cleanup:
    if (request) WinHttpCloseHandle(request);
    if (connection) WinHttpCloseHandle(connection);
    return buffer;
}

static BOOL extract_websocket_path(const char *json, WCHAR *path, size_t cap)
{
    const char *key = "\"webSocketDebuggerUrl\"";
    const char *cursor = json;
    const char *slash;
    char object[16384];
    char type[64], title[2048], url[8192], websocket[4096];
    char utf8_path[4096];
    size_t length;
    while ((cursor = strstr(cursor, key)) != NULL) {
        const char *object_start = cursor;
        const char *object_end = strchr(cursor, '}');
        size_t object_length;
        while (object_start > json && *object_start != '{') object_start--;
        if (*object_start != '{' || !object_end) return FALSE;
        object_length = (size_t)(object_end - object_start + 1);
        if (object_length >= sizeof(object)) { cursor += strlen(key); continue; }
        memcpy(object, object_start, object_length);
        object[object_length] = '\0';
        type[0] = title[0] = url[0] = websocket[0] = '\0';
        if (!quoted_value_after(object, "\"type\"", type, sizeof(type)) || strcmp(type, "page") != 0
            || !quoted_value_after(object, key, websocket, sizeof(websocket))) {
            cursor += strlen(key);
            continue;
        }
        quoted_value_after(object, "\"title\"", title, sizeof(title));
        quoted_value_after(object, "\"url\"", url, sizeof(url));
        if (!((TARGET_TITLE_HINT[0] && strstr(title, TARGET_TITLE_HINT))
            || (TARGET_URL_HINT[0] && strstr(url, TARGET_URL_HINT)))) {
            cursor += strlen(key);
            continue;
        }
        slash = strstr(websocket, "/devtools/");
        if (!slash) { cursor += strlen(key); continue; }
        length = strlen(slash);
        if (!length || length >= sizeof(utf8_path)) return FALSE;
        memcpy(utf8_path, slash, length + 1);
        return utf8_to_wide(utf8_path, path, cap);
    }
    return FALSE;
}

static char *json_escape(const char *text)
{
    size_t input_length = strlen(text);
    size_t capacity = input_length * 2 + 64;
    size_t length = 0;
    char *result = (char *)malloc(capacity);
    if (!result) return NULL;
    for (size_t i = 0; i < input_length; i++) {
        unsigned char ch = (unsigned char)text[i];
        const char *escape = NULL;
        char unicode[7];
        if (ch == '"') escape = "\\\"";
        else if (ch == '\\') escape = "\\\\";
        else if (ch == '\b') escape = "\\b";
        else if (ch == '\f') escape = "\\f";
        else if (ch == '\n') escape = "\\n";
        else if (ch == '\r') escape = "\\r";
        else if (ch == '\t') escape = "\\t";
        else if (ch < 0x20) {
            snprintf(unicode, sizeof(unicode), "\\u%04x", ch);
            escape = unicode;
        }
        size_t add = escape ? strlen(escape) : 1;
        if (length + add + 1 > capacity) {
            capacity = (capacity + add + 1) * 2;
            char *grown = (char *)realloc(result, capacity);
            if (!grown) { free(result); return NULL; }
            result = grown;
        }
        if (escape) { memcpy(result + length, escape, add); length += add; }
        else result[length++] = (char)ch;
    }
    result[length] = '\0';
    return result;
}

static BOOL websocket_wait_for_id(HINTERNET socket_handle, int id, const char *expected_fragment)
{
    BYTE chunk[16384];
    char *message = NULL;
    size_t length = 0, capacity = 0;
    WCHAR needle[32];
    char needle_utf8[32];
    _snwprintf(needle, 32, L"\"id\":%d", id);
    wide_to_utf8(needle, needle_utf8, sizeof(needle_utf8));
    for (;;) {
        DWORD read_count = 0;
        WINHTTP_WEB_SOCKET_BUFFER_TYPE type;
        DWORD result = WinHttpWebSocketReceive(socket_handle, chunk, sizeof(chunk), &read_count, &type);
        if (result != NO_ERROR || type == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) { free(message); return FALSE; }
        if (length + read_count + 1 > capacity) {
            capacity = (length + read_count + 1) * 2;
            char *grown = (char *)realloc(message, capacity);
            if (!grown) { free(message); return FALSE; }
            message = grown;
        }
        memcpy(message + length, chunk, read_count);
        length += read_count;
        message[length] = '\0';
        if (type == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE
            || type == WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE) {
            BOOL matched = strstr(message, needle_utf8) != NULL;
            BOOL failed = matched && (strstr(message, "\"error\"") != NULL
                || strstr(message, "\"exceptionDetails\"") != NULL);
            BOOL expected = !expected_fragment || strstr(message, expected_fragment) != NULL;
            free(message);
            message = NULL;
            length = capacity = 0;
            if (matched) return !failed && expected;
        }
    }
}

static BOOL websocket_send_command(HINTERNET socket_handle, int id, const char *method, const char *params)
{
    size_t length = strlen(method) + strlen(params) + 80;
    char *command = (char *)malloc(length);
    DWORD result;
    if (!command) return FALSE;
    snprintf(command, length, "{\"id\":%d,\"method\":\"%s\",\"params\":%s}", id, method, params);
    result = WinHttpWebSocketSend(
        socket_handle,
        WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE,
        command,
        (DWORD)strlen(command));
    free(command);
    return result == NO_ERROR;
}

static BOOL websocket_command(HINTERNET socket_handle, int id, const char *method, const char *params)
{
    return websocket_send_command(socket_handle, id, method, params)
        && websocket_wait_for_id(socket_handle, id, NULL);
}

static BOOL websocket_command_expect(
    HINTERNET socket_handle,
    int id,
    const char *method,
    const char *params,
    const char *expected_fragment)
{
    return websocket_send_command(socket_handle, id, method, params)
        && websocket_wait_for_id(socket_handle, id, expected_fragment);
}

static HINTERNET open_cdp_websocket(USHORT port, const WCHAR *socket_path, HINTERNET *connection_out)
{
    HINTERNET connection = NULL, request = NULL, websocket = NULL;
    *connection_out = NULL;
    connection = WinHttpConnect(g_http_session, L"127.0.0.1", port, 0);
    if (!connection) goto cleanup;
    request = WinHttpOpenRequest(connection, L"GET", socket_path, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0);
    if (!request || !WinHttpSetOption(request, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, NULL, 0)
        || !WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, NULL, 0, 0, 0)
        || !WinHttpReceiveResponse(request, NULL)) goto cleanup;
    websocket = WinHttpWebSocketCompleteUpgrade(request, 0);
    if (!websocket) goto cleanup;
    WinHttpCloseHandle(request);
    *connection_out = connection;
    return websocket;
cleanup:
    if (request) WinHttpCloseHandle(request);
    if (connection) WinHttpCloseHandle(connection);
    return NULL;
}

static BOOL inject_script(USHORT port, const WCHAR *socket_path, const char *source)
{
    HINTERNET connection = NULL, websocket = NULL;
    char *escaped = NULL, *params = NULL;
    BOOL success = FALSE;
    websocket = open_cdp_websocket(port, socket_path, &connection);
    if (!websocket) goto cleanup;
    escaped = json_escape(source);
    if (!escaped) goto cleanup;
    params = (char *)malloc(strlen(escaped) + 128);
    if (!params) goto cleanup;
    if (!websocket_command(websocket, 1, "Page.enable", "{}")) goto cleanup;
    sprintf(params, "{\"source\":\"%s\"}", escaped);
    if (!websocket_command(websocket, 2, "Page.addScriptToEvaluateOnNewDocument", params)) goto cleanup;
    /* Some older Chromium CDP builds do not deliver the response for a large
       evaluation even after the synchronous bundle has completed. Deliver it
       on one socket, then verify the installed global on a fresh socket. */
    sprintf(params, "{\"expression\":\"%s\"}", escaped);
    if (!websocket_send_command(websocket, 3, "Runtime.evaluate", params)) goto cleanup;
    Sleep(500);
    WinHttpCloseHandle(websocket);
    websocket = NULL;
    WinHttpCloseHandle(connection);
    connection = NULL;
    for (int attempt = 0; attempt < 20 && !success; attempt++) {
        websocket = open_cdp_websocket(port, socket_path, &connection);
        if (websocket) {
            success = websocket_command_expect(
                websocket,
                4,
                "Runtime.evaluate",
                "{\"expression\":\"Boolean(window.__vnRevivalTranslator && window.__vnRevivalTranslator.version)\",\"returnByValue\":true}",
                "\"value\":true");
            WinHttpCloseHandle(websocket);
            websocket = NULL;
            WinHttpCloseHandle(connection);
            connection = NULL;
        }
        if (!success) Sleep(100);
    }
cleanup:
    free(params);
    free(escaped);
    if (websocket) WinHttpCloseHandle(websocket);
    if (connection) WinHttpCloseHandle(connection);
    return success;
}

static BOOL connect_and_inject(USHORT debug_port, const WCHAR *bundle_path, const WCHAR *service_url, const char *token)
{
    DWORD bundle_size = 0;
    char *bundle = read_file_utf8(bundle_path, &bundle_size);
    char service_url_utf8[128];
    char *source;
    size_t source_size;
    DWORD start;
    if (!bundle || !wide_to_utf8(service_url, service_url_utf8, sizeof(service_url_utf8))) {
        free(bundle);
        return FALSE;
    }
    source_size = strlen(bundle) + strlen(service_url_utf8) + strlen(token) + 120;
    source = (char *)malloc(source_size);
    if (!source) { free(bundle); return FALSE; }
    snprintf(
        source,
        source_size,
        "window.__vnRevivalLocalBridge={baseURL:\"%s\",token:\"%s\"};\n%s\n//# sourceURL=%s",
        service_url_utf8, token, bundle, SOURCE_LABEL);
    free(bundle);
    start = GetTickCount();
    while (GetTickCount() - start < 120000) {
        char *targets = http_get_local(debug_port, L"/json/list");
        if (targets) {
            WCHAR socket_path[4096];
            if (extract_websocket_path(targets, socket_path, sizeof(socket_path) / sizeof(socket_path[0]))
                && inject_script(debug_port, socket_path, source)) {
                free(targets);
                free(source);
                return TRUE;
            }
            free(targets);
        }
        Sleep(350);
    }
    free(source);
    return FALSE;
}

static BOOL debug_target_running(USHORT debug_port)
{
    char *targets = http_get_local(debug_port, L"/json/list");
    WCHAR socket_path[4096];
    BOOL found = FALSE;
    if (targets) {
        found = extract_websocket_path(targets, socket_path, sizeof(socket_path) / sizeof(socket_path[0]));
        free(targets);
    }
    return found;
}

static void cleanup(void)
{
    if (g_service_process) {
        TerminateProcess(g_service_process, 0);
        WaitForSingleObject(g_service_process, 3000);
        CloseHandle(g_service_process);
        g_service_process = NULL;
    }
    if (g_http_session) {
        WinHttpCloseHandle(g_http_session);
        g_http_session = NULL;
    }
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, PWSTR command_line, int show_command)
{
    WCHAR executable[PATH_CAP], executable_dir[PATH_CAP], resources[PATH_CAP], bundle[PATH_CAP];
    WCHAR game_path[PATH_CAP], steam_path[PATH_CAP], token_wide[64], service_url[128];
    char token_utf8[64];
    const WCHAR *game_process_name;
    USHORT debug_port, service_port;
    WSADATA winsock;
    (void)instance; (void)previous; (void)command_line; (void)show_command;
    if (WSAStartup(MAKEWORD(2, 2), &winsock) != 0 || CoInitializeEx(NULL, COINIT_APARTMENTTHREADED) < 0) {
        show_error(L"Could not initialize the required Windows components.");
        return 1;
    }
    atexit(cleanup);
    GetModuleFileNameW(NULL, executable, PATH_CAP);
    parent_dir(executable, executable_dir);
    path_join(resources, PATH_CAP, executable_dir, L"resources");
    path_join(bundle, PATH_CAP, resources, L"translator.bundle.js");
    if (!file_exists(bundle)) {
        show_error(L"The application is incomplete: translator.bundle.js is missing.");
        return 1;
    }
    game_path[0] = steam_path[0] = L'\0';
    if (consume_reselect_marker()) {
        if (!choose_game_executable(game_path)) {
            show_error(L"The executable for " GAME_TITLE L" was not selected.");
            return 1;
        }
        save_game_path(game_path);
        find_steam_executable(steam_path);
    } else if (load_saved_game_path(game_path)) {
        find_steam_executable(steam_path);
    } else if (!find_steam_game(game_path, steam_path)) {
        if (!choose_game_executable(game_path)) {
            show_error(L"The executable for " GAME_TITLE L" was not selected.");
            return 1;
        }
        save_game_path(game_path);
        find_steam_executable(steam_path);
    }
    if (steam_path[0] && !is_steam_library_game_path(game_path)) steam_path[0] = L'\0';
    game_process_name = wcsrchr(game_path, L'\\');
    game_process_name = game_process_name ? game_process_name + 1 : game_path;
    if (process_running(game_process_name)) {
        show_error(GAME_TITLE L" is already running. Close the game and launch it through " APP_TITLE L".");
        return 1;
    }
    debug_port = free_loopback_port(9317, 9399);
    service_port = free_loopback_port(9400, 9499);
    if (!debug_port || !service_port || !make_token(token_wide, 64, token_utf8, sizeof(token_utf8))) {
        show_error(L"Could not prepare the translator's local ports.");
        return 1;
    }
    if (!start_local_service(resources, service_port, debug_port, token_wide, service_url, sizeof(service_url) / sizeof(service_url[0]))) {
        show_error(L"Could not start the local translation helper. Make sure the translator archive was fully extracted.");
        return 1;
    }
    g_http_session = WinHttpOpen(
        L"VN Revival " APP_TITLE L"/" APP_VERSION,
        WINHTTP_ACCESS_TYPE_NO_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0);
    if (g_http_session) WinHttpSetTimeouts(g_http_session, 2000, 2000, 2000, 2000);
    if (!g_http_session) {
        show_error(L"Could not initialize the translator's local connection.");
        return 1;
    }
    if (!launch_game(steam_path, game_path, game_process_name, debug_port)) {
        if (steam_path[0]) {
            show_error(L"Steam did not start " GAME_TITLE L". Make sure Steam is running and signed in, then try again.");
        } else {
            show_error(L"Could not launch " GAME_TITLE L".");
        }
        return 1;
    }
    if (!connect_and_inject(debug_port, bundle, service_url, token_utf8)) {
        show_error(L"The game started, but the translator could not connect. Close the game and try again.");
        return 1;
    }
    {
        int missing_target_checks = 0;
        while (process_running(game_process_name)) {
            Sleep(1500);
            if (debug_target_running(debug_port)) {
                missing_target_checks = 0;
            } else if (++missing_target_checks >= 3) {
                break;
            }
        }
    }
    CoUninitialize();
    WSACleanup();
    return 0;
}
