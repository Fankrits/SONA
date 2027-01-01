// Stands in for a program SONA runs by name, such as powershell.exe or curl.exe, in the feature
// test: runs standins/tools.py under that name, with the same arguments and pipes, and ends with it.
// Python is %SONA_TEST_PYTHON% and tools.py is in %SONA_TEST_STANDINS%.
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <stdlib.h>
#include <wchar.h>

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, PWSTR arguments, int show) {
    (void)instance;
    (void)previous;
    (void)show;
    WCHAR self[MAX_PATH];
    if (!GetModuleFileNameW(NULL, self, MAX_PATH)) return 127;
    WCHAR *name = wcsrchr(self, L'\\') + 1;
    WCHAR *extension = wcsrchr(name, L'.');
    if (extension) *extension = L'\0';

    const WCHAR *python = _wgetenv(L"SONA_TEST_PYTHON"), *standins = _wgetenv(L"SONA_TEST_STANDINS");
    if (!python || !standins) return 127;
    size_t cap = wcslen(python) + wcslen(standins) + wcslen(name) + wcslen(arguments) + 32;
    WCHAR *line = malloc(cap * sizeof *line);
    if (!line) return 127;
    _snwprintf(line, cap, L"\"%ls\" \"%ls\\tools.py\" --as %ls %ls", python, standins, name, arguments);

    // Ending this program ends Python with it.
    HANDLE job = CreateJobObjectW(NULL, NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = { 0 };
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits);

    STARTUPINFOW start = { .cb = sizeof start, .dwFlags = STARTF_USESTDHANDLES };
    start.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    start.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    start.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    PROCESS_INFORMATION process;
    if (!CreateProcessW(NULL, line, NULL, NULL, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED, NULL, NULL, &start,
                        &process)) {
        return 127;
    }
    AssignProcessToJobObject(job, process.hProcess);
    ResumeThread(process.hThread);
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 127;
    GetExitCodeProcess(process.hProcess, &code);
    return (int)code;
}
