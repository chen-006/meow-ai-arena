// Launch a Classic Arena compiler or Bot using the same capability-free
// AppContainer approach as the referee's isolated original-client runner.
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <userenv.h>
#include <sddl.h>
#include <cstdio>
#include <string>
#include <vector>

namespace {
using Text = std::wstring;

Text quote(const Text& argument) {
    Text result = L"\"";
    size_t slashes = 0;
    for (wchar_t character : argument) {
        if (character == L'\\') {
            ++slashes;
            continue;
        }
        result.append(character == L'"' ? slashes * 2 + 1 : slashes, L'\\');
        result += character;
        slashes = 0;
    }
    result.append(slashes * 2, L'\\');
    return result + L"\"";
}

int fail(const wchar_t* status, const char* operation, DWORD error = GetLastError()) {
    if (auto report = _wfopen(status, L"wb")) {
        fprintf(report, "%s: %lu\n", operation, error);
        fclose(report);
    }
    return 125;
}

std::vector<wchar_t> environment_block(const Text& work, const Text& tools) {
    wchar_t system[MAX_PATH + 1]{};
    if (!GetWindowsDirectoryW(system, MAX_PATH)) return {};
    const Text windows = system;
    const Text path = tools.empty() ? windows + L"\\System32" : tools + L";" + windows + L"\\System32";
    const std::vector<Text> values = {
        L"APPDATA=" + work, L"LOCALAPPDATA=" + work, L"PATH=" + path,
        L"SystemDrive=" + windows.substr(0, 2), L"SystemRoot=" + windows,
        L"TEMP=" + work, L"TMP=" + work, L"USERPROFILE=" + work, L"WINDIR=" + windows,
    };
    std::vector<wchar_t> block;
    for (const Text& value : values) {
        block.insert(block.end(), value.begin(), value.end());
        block.push_back(L'\0');
    }
    block.push_back(L'\0');
    return block;
}

bool inherit(DWORD kind, HANDLE& copy) {
    const HANDLE original = GetStdHandle(kind);
    return original && original != INVALID_HANDLE_VALUE &&
        DuplicateHandle(GetCurrentProcess(), original, GetCurrentProcess(), &copy, 0, TRUE, DUPLICATE_SAME_ACCESS);
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 7) return 125;
    const wchar_t* status = argv[3];
    const bool compiling = Text(argv[1]) == L"compile";
    if (!compiling && Text(argv[1]) != L"bot") return 125;
    PSID sid = nullptr;
    if (!ConvertStringSidToSidW(argv[2], &sid)) return fail(status, "parse AppContainer SID");

    SECURITY_CAPABILITIES capabilities{};
    capabilities.AppContainerSid = sid;
    HANDLE standard[3]{};
    if (!inherit(STD_INPUT_HANDLE, standard[0]) || !inherit(STD_OUTPUT_HANDLE, standard[1]) ||
        !inherit(STD_ERROR_HANDLE, standard[2])) return fail(status, "duplicate standard handles");

    SIZE_T available = 0;
    InitializeProcThreadAttributeList(nullptr, 2, 0, &available);
    std::vector<BYTE> memory(available);
    auto attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(memory.data());
    if (!InitializeProcThreadAttributeList(attributes, 2, 0, &available) ||
        !UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES,
                                   &capabilities, sizeof(capabilities), nullptr, nullptr) ||
        !UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                   standard, sizeof(standard), nullptr, nullptr)) {
        return fail(status, "configure restricted token and standard handles");
    }

    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
    limits.BasicLimitInformation.ActiveProcessLimit = compiling ? 16 : 1;
    if (!job || !SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits))) {
        return fail(status, "configure process job");
    }

    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = standard[0];
    startup.StartupInfo.hStdOutput = standard[1];
    startup.StartupInfo.hStdError = standard[2];
    startup.lpAttributeList = attributes;
    auto environment = environment_block(argv[4], argv[5]);
    if (environment.empty()) return fail(status, "construct environment");
    Text command = quote(argv[6]);
    for (int index = 7; index < argc; ++index) command += L" " + quote(argv[index]);
    PROCESS_INFORMATION child{};
    const DWORD flags = EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT |
        CREATE_NO_WINDOW | CREATE_SUSPENDED;
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    if (!CreateProcessW(argv[6], command.data(), nullptr, nullptr, TRUE, flags,
                        environment.data(), argv[4], &startup.StartupInfo, &child)) {
        return fail(status, "start AppContainer process");
    }
    if (!AssignProcessToJobObject(job, child.hProcess)) {
        const auto error = GetLastError();
        TerminateProcess(child.hProcess, 125);
        return fail(status, "assign child to process job", error);
    }
    auto report = _wfopen(status, L"wb");
    if (!report) return 125;
    fputs("started\n", report);
    fclose(report);
    if (ResumeThread(child.hThread) == DWORD(-1)) return fail(status, "resume isolated process");
    for (HANDLE stream : standard) CloseHandle(stream);
    CloseHandle(GetStdHandle(STD_INPUT_HANDLE));
    CloseHandle(GetStdHandle(STD_OUTPUT_HANDLE));
    CloseHandle(GetStdHandle(STD_ERROR_HANDLE));
    DWORD code = 125;
    if (WaitForSingleObject(child.hProcess, INFINITE) != WAIT_OBJECT_0 || !GetExitCodeProcess(child.hProcess, &code)) {
        return fail(status, "wait for isolated process");
    }
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    CloseHandle(job);
    DeleteProcThreadAttributeList(attributes);
    LocalFree(sid);
    return static_cast<int>(code);
}
