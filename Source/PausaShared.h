#pragma once
// =============================================================================
//  Estado global do Meia Noite Pausa (um por processo da DAW)
//  - dose do dia, tempo de escuta, pausas, calibracao, lembrete
//  - salvo em %APPDATA%\Meia Noite Producoes\Pausa\estado.xml
//  - so UMA instancia mede por vez (a "lider"), para nao contar em dobro
// =============================================================================
#include <JuceHeader.h>
#include <atomic>

namespace pausa
{
    constexpr double kDefaultCalibDbA   = 78.0;   // estimativa sem calibracao
    constexpr double kListenThresholdDb = 45.0;   // abaixo disso conta como silencio
    constexpr int64_t kAutoBreakMs      = 5 * 60 * 1000;      // 5 min de silencio = pausa
    constexpr int64_t kDayResetMs       = 8 * 3600 * 1000;    // 8 h sem escuta = novo dia
    constexpr double kIdealLowDb = 73.0, kIdealHighDb = 83.0;

    inline void atomicAdd (std::atomic<double>& a, double v) noexcept
    {
        double cur = a.load (std::memory_order_relaxed);
        while (! a.compare_exchange_weak (cur, cur + v, std::memory_order_relaxed)) {}
    }

    class Shared : private juce::Timer
    {
    public:
        Shared()
        {
            load();
            startTimerHz (2);
        }

        ~Shared() override
        {
            stopTimer();
            save();
        }

        // ---------- medicao (escrita pela instancia lider, no audio) ----------
        std::atomic<double> dose { 0.0 };           // 1.0 = 100 %
        std::atomic<double> listenSecondsToday { 0.0 };
        std::atomic<int64_t> lastLoudMs { 0 };      // relogio de parede (ms desde 1970)

        // niveis atuais (dBA SPL), publicados pela lider
        std::atomic<float> levelNow { -100.0f };    // constante "slow" 1 s
        std::atomic<float> level1Min { -100.0f };   // media exponencial ~1 min
        std::atomic<float> peakToday { -100.0f };
        std::atomic<juce::uint32> lastWindowTick { 0 }; // Time::getMillisecondCounter da ultima medicao

        bool levelsFresh() const noexcept
        {
            return lastWindowTick.load() != 0 && juce::Time::getMillisecondCounter() - lastWindowTick.load() < 1000;
        }

        // ---------- configuracao ----------
        std::atomic<float> calibDbA { (float) kDefaultCalibDbA };
        std::atomic<bool>  calibrated { false };
        std::atomic<int>   reminderMinutes { 60 };

        // ---------- lideranca ----------
        bool tryLead (const void* who) noexcept
        {
            const auto now = juce::Time::getMillisecondCounter();
            const void* cur = leader.load();
            if (cur == who) { leaderBeat.store (now); return true; }
            if (cur == nullptr || now - leaderBeat.load() > 2000)
            {
                if (leader.compare_exchange_strong (cur, who)) { leaderBeat.store (now); return true; }
            }
            return false;
        }
        void release (const void* who) noexcept
        {
            const void* expected = who;
            leader.compare_exchange_strong (expected, nullptr);
        }
        bool isLeader (const void* who) const noexcept { return leader.load() == who; }
        bool leaderActive() const noexcept
        {
            return leader.load() != nullptr && juce::Time::getMillisecondCounter() - leaderBeat.load() < 2000;
        }

        // ---------- pausas (calculado no timer, lido pela tela) ----------
        int64_t listeningRunStartMs() const noexcept { return runStart.load(); }
        bool    isListening() const noexcept         { return runStart.load() != 0; }

        void userTookBreak()
        {
            runStart.store (isRecentlyLoud() ? nowMs() : 0);
            lastBreakMs.store (nowMs());
            save();
        }

        void resetDay()
        {
            dose.store (0.0);
            listenSecondsToday.store (0.0);
            peakToday.store (-100.0f);
            runStart.store (isRecentlyLoud() ? nowMs() : 0);
            save();
        }

        void setCalibration (float dbA)
        {
            calibDbA.store (dbA);
            calibrated.store (true);
            save();
        }

        void setReminder (int minutes)
        {
            reminderMinutes.store (minutes);
            save();
        }

        static int64_t nowMs() { return juce::Time::currentTimeMillis(); }

        static juce::File stateFile()
        {
            return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                       .getChildFile ("Meia Noite Producoes").getChildFile ("Pausa").getChildFile ("estado.xml");
        }

        void save()
        {
            const juce::ScopedLock sl (fileLock);
            juce::XmlElement x ("MeiaNoitePausa");
            x.setAttribute ("versao", 1);
            x.setAttribute ("dose", dose.load());
            x.setAttribute ("escutaHojeSeg", listenSecondsToday.load());
            x.setAttribute ("picoHoje", (double) peakToday.load());
            x.setAttribute ("ultimoSomMs", juce::String (lastLoudMs.load()));
            x.setAttribute ("inicioEscutaMs", juce::String (runStart.load()));
            x.setAttribute ("calibracaoDbA", (double) calibDbA.load());
            x.setAttribute ("calibrado", calibrated.load());
            x.setAttribute ("lembreteMin", reminderMinutes.load());
            const auto f = stateFile();
            f.getParentDirectory().createDirectory();
            x.writeTo (f);
        }

    private:
        bool isRecentlyLoud() const { return nowMs() - lastLoudMs.load() < 3000; }

        void load()
        {
            const juce::ScopedLock sl (fileLock);
            auto x = juce::XmlDocument::parse (stateFile());
            if (x == nullptr || ! x->hasTagName ("MeiaNoitePausa"))
                return;

            calibDbA.store ((float) juce::jlimit (50.0, 110.0, x->getDoubleAttribute ("calibracaoDbA", kDefaultCalibDbA)));
            calibrated.store (x->getBoolAttribute ("calibrado", false));
            reminderMinutes.store (juce::jlimit (15, 120, x->getIntAttribute ("lembreteMin", 60)));

            const int64_t lastLoud = x->getStringAttribute ("ultimoSomMs").getLargeIntValue();
            if (nowMs() - lastLoud < kDayResetMs)
            {
                dose.store (x->getDoubleAttribute ("dose", 0.0));
                listenSecondsToday.store (x->getDoubleAttribute ("escutaHojeSeg", 0.0));
                peakToday.store ((float) x->getDoubleAttribute ("picoHoje", -100.0));
                lastLoudMs.store (lastLoud);
                const int64_t rs = x->getStringAttribute ("inicioEscutaMs").getLargeIntValue();
                if (rs != 0 && nowMs() - lastLoud < kAutoBreakMs)
                    runStart.store (rs);
            }
        }

        void timerCallback() override
        {
            const int64_t now = nowMs();
            const int64_t lastLoud = lastLoudMs.load();
            const bool loudRecently = lastLoud != 0 && now - lastLoud < 3000;

            // inicio / fim de um trecho de escuta continua
            if (loudRecently && runStart.load() == 0)
                runStart.store (now);
            else if (! loudRecently && runStart.load() != 0 && now - lastLoud >= kAutoBreakMs)
                runStart.store (0); // pausa automatica: 5 min de silencio

            // novo dia: 8 h sem escuta
            if (lastLoud != 0 && now - lastLoud >= kDayResetMs && dose.load() > 0.0)
            {
                dose.store (0.0);
                listenSecondsToday.store (0.0);
                peakToday.store (-100.0f);
            }

            if (++ticks % 30 == 0) // a cada 15 s
                save();
        }

        std::atomic<const void*> leader { nullptr };
        std::atomic<juce::uint32> leaderBeat { 0 };
        std::atomic<int64_t> runStart { 0 };
        std::atomic<int64_t> lastBreakMs { 0 };
        juce::CriticalSection fileLock;
        int ticks = 0;
    };
}
