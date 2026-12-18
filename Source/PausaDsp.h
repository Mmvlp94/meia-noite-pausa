#pragma once
// =============================================================================
//  Meia Noite Pausa - matematica de medicao (sem dependencia do JUCE)
//  - Filtro de ponderacao A (IEC 61672), em biquads, com pre-distorcao dos polos
//  - Ruido rosa (Paul Kellet) para calibracao
//  - Dose NIOSH: 85 dBA por 8 h = 100 %, troca de 3 dB
// =============================================================================
#include <cmath>
#include <algorithm>
#include <cstdint>
#include <array>
#include <vector>
#include <complex>

namespace pausa
{
    constexpr double kPi = 3.14159265358979323846;

    // ------------------------------------------------------------- NIOSH
    constexpr double kCriterionDb   = 85.0;          // nivel de referencia (dBA)
    constexpr double kCriterionSecs = 8.0 * 3600.0;  // 8 horas
    constexpr double kExchangeDb    = 3.0;           // troca de 3 dB

    // Tempo permitido (s) a um nivel L (dBA) ate 100 % da dose
    inline double allowedSeconds (double levelDbA)
    {
        return kCriterionSecs / std::pow (2.0, (levelDbA - kCriterionDb) / kExchangeDb);
    }

    // Fracao da dose (1.0 = 100 %) acumulada em 'secs' segundos ao nivel L
    inline double doseIncrement (double levelDbA, double secs)
    {
        return secs / allowedSeconds (levelDbA);
    }

    // ------------------------------------------------------------- Biquad
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        double z1 = 0, z2 = 0;

        inline double process (double x) noexcept
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
        void reset() noexcept { z1 = z2 = 0; }

        std::complex<double> response (double w) const
        {
            const std::complex<double> z1c = std::polar (1.0, -w), z2c = std::polar (1.0, -2.0 * w);
            return (b0 + b1 * z1c + b2 * z2c) / (1.0 + a1 * z1c + a2 * z2c);
        }

        // transformacao bilinear de H(s) = (n2 s^2 + n1 s + n0) / (d2 s^2 + d1 s + d0)
        static Biquad bilinear (double n2, double n1, double n0, double d2, double d1, double d0, double fs)
        {
            const double K = 2.0 * fs, K2 = K * K;
            const double B0 = n2 * K2 + n1 * K + n0, B1 = 2.0 * n0 - 2.0 * n2 * K2, B2 = n2 * K2 - n1 * K + n0;
            const double A0 = d2 * K2 + d1 * K + d0, A1 = 2.0 * d0 - 2.0 * d2 * K2, A2 = d2 * K2 - d1 * K + d0;
            Biquad q;
            q.b0 = B0 / A0; q.b1 = B1 / A0; q.b2 = B2 / A0; q.a1 = A1 / A0; q.a2 = A2 / A0;
            return q;
        }
    };

    // ------------------------------------------------------------- Ponderacao A
    class AWeighting
    {
    public:
        void prepare (double fs)
        {
            sampleRate = fs;
            // frequencias dos polos (IEC 61672-1)
            const double f1 = 20.598997, f2 = 107.65265, f3 = 737.86223, f4 = 12194.217;
            auto warp = [fs] (double f) { return 2.0 * fs * std::tan (kPi * std::min (f, fs * 0.49) / fs); };
            const double w1 = warp (f1), w2 = warp (f2), w3 = warp (f3), w4 = warp (f4);

            // s^2 / (s + w1)^2
            sections[0] = Biquad::bilinear (1, 0, 0, 1, 2 * w1, w1 * w1, fs);
            // s^2 / ((s + w2)(s + w3))
            sections[1] = Biquad::bilinear (1, 0, 0, 1, w2 + w3, w2 * w3, fs);
            // w4^2 / (s + w4)^2
            sections[2] = Biquad::bilinear (0, 0, w4 * w4, 1, 2 * w4, w4 * w4, fs);

            // normaliza: 0 dB em 1 kHz
            const double mag = std::abs (rawResponse (1000.0));
            gain = mag > 0 ? 1.0 / mag : 1.0;
            reset();
        }

        void reset() { for (auto& s : sections) s.reset(); }

        inline double process (double x) noexcept
        {
            x *= gain;
            for (auto& s : sections) x = s.process (x);
            return x;
        }

        // resposta em dB numa frequencia (para teste)
        double responseDb (double f) const { return 20.0 * std::log10 (std::abs (rawResponse (f)) * gain); }

    private:
        std::complex<double> rawResponse (double f) const
        {
            const double w = 2.0 * kPi * f / sampleRate;
            std::complex<double> h (1.0, 0.0);
            for (auto& s : sections) h *= s.response (w);
            return h;
        }

        std::array<Biquad, 3> sections;
        double gain = 1.0, sampleRate = 48000.0;
    };

    // ------------------------------------------------------------- Ruido rosa
    class PinkNoise
    {
    public:
        void seed (uint32_t s) { state = s ? s : 1u; b0 = b1 = b2 = 0; }

        inline double next() noexcept
        {
            // xorshift32 -> branco uniforme em [-1, 1)
            state ^= state << 13; state ^= state >> 17; state ^= state << 5;
            const double w = (double) state * (2.0 / 4294967296.0) - 1.0;
            b0 = 0.99765 * b0 + w * 0.0990460;
            b1 = 0.96300 * b1 + w * 0.2965164;
            b2 = 0.57000 * b2 + w * 1.0526913;
            return b0 + b1 + b2 + w * 0.1848;
        }

    private:
        uint32_t state = 0x1234567u;
        double b0 = 0, b1 = 0, b2 = 0;
    };

    // Mede o ruido de calibracao uma vez por taxa de amostragem:
    //  gain  -> fator que deixa o ruido rosa em -20 dBFS RMS
    //  refA  -> nivel ponderado A (dBFS) desse ruido ja ajustado
    struct CalibrationReference
    {
        double gain = 0.1;
        double refADbFs = -20.0;

        void compute (double fs)
        {
            const int n = (int) (fs * 12.0), skip = (int) (fs * 2.0);
            PinkNoise pn; pn.seed (0xC0FFEEu);
            std::vector<double> buf ((size_t) n);
            double sumSq = 0;
            for (int i = 0; i < n; ++i)
            {
                buf[(size_t) i] = pn.next();
                if (i >= skip) sumSq += buf[(size_t) i] * buf[(size_t) i];
            }
            const double rms = std::sqrt (sumSq / (n - skip));
            gain = 0.1 / rms; // -20 dBFS

            AWeighting aw; aw.prepare (fs);
            double sumA = 0;
            for (int i = 0; i < n; ++i)
            {
                const double y = aw.process (buf[(size_t) i] * gain);
                if (i >= skip) sumA += y * y;
            }
            refADbFs = 10.0 * std::log10 (sumA / (n - skip));
        }
    };

    inline double msToDb (double ms) { return 10.0 * std::log10 (std::max (ms, 1.0e-20)); }
}
