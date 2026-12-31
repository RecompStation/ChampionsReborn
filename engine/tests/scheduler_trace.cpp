// Optional Windows x64 sampler. Only write named runner threads. A snapshot
// can miss short waits and cannot reconstruct exact context switch times.
#define NOMINMAX
#include <windows.h>
#include <winternl.h>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unordered_map>
#include <vector>

int main(int argc, char **argv) {
    if (argc != 2) return 1;
    const auto pid = std::strtoul(argv[1], nullptr, 10);
    if (!pid) return 1;
    static_assert(sizeof(SYSTEM_PROCESS_INFORMATION) == 256 && sizeof(SYSTEM_THREAD_INFORMATION) == 80);
    std::vector<unsigned char> data(4 << 20);
    std::unordered_map<DWORD, std::wstring> names;
    LARGE_INTEGER frequency{}, tick{};
    QueryPerformanceFrequency(&frequency);
    const auto end = GetTickCount64() + 55000;
    std::puts("ns,thread,state,reason");
    while (GetTickCount64() < end) {
        ULONG needed = 0;
        auto status = NtQuerySystemInformation(SystemProcessInformation, data.data(),
                                               static_cast<ULONG>(data.size()), &needed);
        if (needed > data.size() && needed < (64u << 20)) {
            data.resize(needed + 65536);
            continue;
        }
        if (status < 0) return 2;
        QueryPerformanceCounter(&tick);
        const auto ns = (tick.QuadPart / frequency.QuadPart) * 1000000000LL +
                        (tick.QuadPart % frequency.QuadPart) * 1000000000LL / frequency.QuadPart;
        auto *proc = reinterpret_cast<SYSTEM_PROCESS_INFORMATION *>(data.data());
        while (reinterpret_cast<ULONG_PTR>(proc->UniqueProcessId) != pid) {
            if (!proc->NextEntryOffset) return 0;
            proc = reinterpret_cast<SYSTEM_PROCESS_INFORMATION *>(
                reinterpret_cast<unsigned char *>(proc) + proc->NextEntryOffset);
        }
        auto *threads = reinterpret_cast<SYSTEM_THREAD_INFORMATION *>(proc + 1);
        for (ULONG i = 0; i < proc->NumberOfThreads; ++i) {
            const auto &thread = threads[i];
            const auto id = static_cast<DWORD>(reinterpret_cast<ULONG_PTR>(thread.ClientId.UniqueThread));
            if (!names.count(id)) {
                HANDLE h = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, id);
                if (!h) continue;
                PWSTR text = nullptr;
                if (SUCCEEDED(GetThreadDescription(h, &text))) {
                    if (text) names[id] = text;
                    LocalFree(text);
                }
                CloseHandle(h);
            }
            const auto &name = names[id];
            if (name == L"ps2 main" || name == L"ps2 emulation" || name == L"ps2 vu1" || name == L"ps2 gpu")
                std::printf("%lld,%ls,%lu,%lu\n", ns, name.c_str(), thread.ThreadState, thread.WaitReason);
        }
        Sleep(3);
    }
}
