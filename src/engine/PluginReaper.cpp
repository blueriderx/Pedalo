#include "PluginReaper.h"

#include <thread>
#if JUCE_WINDOWS
 #define NOMINMAX
 #include <windows.h>
#else
 #include <dlfcn.h>
 #include <execinfo.h>
 #include <unistd.h>
#endif

namespace
{
struct Waiting
{
    std::unique_ptr<juce::AudioPluginInstance> instance;
    juce::uint32 since;
};

struct State
{
    std::vector<Waiting> waiting;
    bool used = false, collecting = false;
};

State& state()
{
    static auto* s = new State; // never destroyed: plug-ins must not be deleted by static destructors
    return *s;
}
} // namespace

void PluginReaper::add (std::unique_ptr<juce::AudioPluginInstance> p)
{
    if (p == nullptr)
        return;
    p->setPlayHead (nullptr);
    state().used = true;
    state().waiting.push_back ({ std::move (p), juce::Time::getMillisecondCounter() });
}

void PluginReaper::collect()
{
    auto& s = state();
    if (s.collecting || s.waiting.empty() || juce::Time::getMillisecondCounter() - s.waiting.front().since < (juce::uint32) graceMs || isPluginOnStack())
        return;

    // Destructors may pump messages and so get us back here.
    const juce::ScopedValueSetter<bool> guard (s.collecting, true);
    auto next = std::move (s.waiting.front().instance);
    s.waiting.erase (s.waiting.begin());
    next->releaseResources();
    next.reset();
}

void PluginReaper::collectAll()
{
    auto& s = state();
    auto all = std::exchange (s.waiting, {});
    for (auto& w : all)
    {
        if (s.collecting || isPluginOnStack())
        {
            w.instance.release();
            continue;
        }
        w.instance->releaseResources();
        w.instance.reset();
    }
}

int PluginReaper::numWaiting() { return (int) state().waiting.size(); }
bool PluginReaper::anyPluginUsed() { return state().used; }

bool PluginReaper::isPluginOnStack()
{
    void* frames[256];
   #if JUCE_WINDOWS
    const auto n = CaptureStackBackTrace (0, 256, frames, nullptr);
    HMODULE last = nullptr;
    for (int i = 0; i < n; ++i)
    {
        HMODULE module = nullptr;
        if (! GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCWSTR> (frames[i]), &module) || module == last)
            continue;
        last = module;
        wchar_t path[1024] {};
        GetModuleFileNameW (module, path, 1023);
        if (juce::String (path).endsWithIgnoreCase (".vst3"))
            return true;
    }
   #elif ! JUCE_ANDROID // no plug-ins there, and backtrace() needs Android 13
    const auto n = backtrace (frames, 256);
    for (int i = 0; i < n; ++i)
        if (Dl_info info {}; dladdr (frames[i], &info) != 0 && info.dli_fname != nullptr)
            if (const auto path = juce::String::fromUTF8 (info.dli_fname); path.containsIgnoreCase (".vst3/") || path.containsIgnoreCase (".component/"))
                return true;
   #endif
    return false;
}

static void endProcess (int code)
{
   #if JUCE_WINDOWS
    TerminateProcess (GetCurrentProcess(), (UINT) code);
   #else
    _exit (code);
   #endif
}

void exitImmediately (int code)
{
    std::fflush (nullptr);
    endProcess (code);
    std::abort(); // not reached
}

void exitWithin (int ms)
{
    std::thread ([ms]
    {
        juce::Thread::sleep (ms);
        endProcess (0);
    }).detach();
}
