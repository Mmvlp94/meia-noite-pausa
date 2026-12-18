#include "PluginEditor.h"

using namespace mn::colours;

namespace
{
    // textos com acento: o codigo-fonte e UTF-8 (MSVC compila com /utf-8)
    juce::String tx (const char* s) { return juce::String::fromUTF8 (s); }

    const juce::Colour warnColour   (0xffe39a4a);
    const juce::Colour dangerColour (0xffd9573c);
    const juce::Colour okColour     (0xff9fbf7a);

    juce::String formatDuration (double secs)
    {
        if (secs < 0) secs = 0;
        const int totalMin = (int) std::floor (secs / 60.0);
        const int h = totalMin / 60, m = totalMin % 60;
        if (h == 0) return juce::String (m) + " min";
        return juce::String (h) + " h " + juce::String (m).paddedLeft ('0', 2) + " min";
    }

    juce::String formatDb (float db)
    {
        return juce::String (db, 1).replaceCharacter ('.', ',');
    }

    constexpr float kMeterMin = 40.0f, kMeterMax = 100.0f;
}

MeiaNoitePausaEditor::MeiaNoitePausaEditor (MeiaNoitePausaProcessor& p)
    : AudioProcessorEditor (p), proc (p), shared (*p.shared)
{
    setLookAndFeel (&lnf);

    // --- calibracao: valor lido no decibelimetro com o ruido de -20 dBFS ---
    mn::setupKnob (calibKnob);
    calibKnob.setRange (60.0, 100.0, 0.5);
    calibKnob.setValue (shared.calibDbA.load(), juce::dontSendNotification);
    calibKnob.textFromValueFunction = [] (double v) { return formatDb ((float) v) + " dBA"; };
    calibKnob.setDoubleClickReturnValue (true, pausa::kDefaultCalibDbA);
    calibKnob.onValueChange = [this]
    {
        shared.calibDbA.store ((float) calibKnob.getValue());
        shared.calibrated.store (true);
    };
    calibKnob.onDragEnd = [this] { shared.save(); };
    addAndMakeVisible (calibKnob);

    // --- lembrete de pausa ---
    mn::setupKnob (reminderKnob);
    reminderKnob.setRange (15.0, 120.0, 5.0);
    reminderKnob.setValue (shared.reminderMinutes.load(), juce::dontSendNotification);
    reminderKnob.textFromValueFunction = [] (double v) { return juce::String ((int) v) + " min"; };
    reminderKnob.setDoubleClickReturnValue (true, 60.0);
    reminderKnob.onValueChange = [this] { shared.reminderMinutes.store ((int) reminderKnob.getValue()); };
    reminderKnob.onDragEnd = [this] { shared.save(); };
    addAndMakeVisible (reminderKnob);

    calibButton.setClickingTogglesState (false);
    calibButton.onClick = [this]
    {
        if (proc.isCalibrating()) proc.stopCalibration();
        else proc.startCalibration();
    };
    breakButton.onClick = [this] { shared.userTookBreak(); };
    resetButton.onClick = [this]
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (now < resetArmedUntil)
        {
            shared.resetDay();
            resetArmedUntil = 0.0;
            resetButton.setButtonText ("ZERAR DIA");
        }
        else
        {
            resetArmedUntil = now + 3000.0;
            resetButton.setButtonText ("CONFIRMAR?");
        }
    };
    for (auto* b : { &calibButton, &breakButton, &resetButton })
        addAndMakeVisible (*b);

    setSize (1000, 640);
    startTimerHz (20);
}

MeiaNoitePausaEditor::~MeiaNoitePausaEditor()
{
    setLookAndFeel (nullptr);
}

void MeiaNoitePausaEditor::timerCallback()
{
    ++frame;
    pulse = 0.5f + 0.5f * std::sin ((float) frame * 0.16f);

    if (resetArmedUntil > 0.0 && juce::Time::getMillisecondCounterHiRes() > resetArmedUntil)
    {
        resetArmedUntil = 0.0;
        resetButton.setButtonText ("ZERAR DIA");
    }

    const bool cal = proc.isCalibrating();
    calibButton.setToggleState (cal, juce::dontSendNotification);
    calibButton.setButtonText (cal ? "PARAR RUIDO" : "CALIBRAR");

    if (! calibKnob.isMouseButtonDown() && std::abs (calibKnob.getValue() - shared.calibDbA.load()) > 0.01)
        calibKnob.setValue (shared.calibDbA.load(), juce::dontSendNotification);
    if (! reminderKnob.isMouseButtonDown() && (int) reminderKnob.getValue() != shared.reminderMinutes.load())
        reminderKnob.setValue (shared.reminderMinutes.load(), juce::dontSendNotification);

    repaint();
}

MeiaNoitePausaEditor::Status MeiaNoitePausaEditor::computeStatus() const
{
    if (proc.isCalibrating())
        return { tx ("Calibrando: meça com o app (dBA, resposta lenta) na sua posição de escuta e gire CALIBRAÇÃO até o valor lido. Restam ")
                     + juce::String ((int) std::ceil (proc.calibrationSecondsLeft())) + " s.", Mood::info };

    const bool fresh = shared.levelsFresh();
    const double dose = shared.dose.load();
    const float l1 = shared.level1Min.load(), now = shared.levelNow.load();
    const bool listening = shared.isListening();
    const double runSecs = listening ? (pausa::Shared::nowMs() - shared.listeningRunStartMs()) / 1000.0 : 0.0;
    const bool breakDue = listening && runSecs >= shared.reminderMinutes.load() * 60.0;

    if (dose >= 1.0)
        return { tx ("Dose do dia estourada. O ideal é parar por hoje; se precisar continuar, trabalhe bem baixo."), Mood::danger };
    if (fresh && l1 > pausa::kCriterionDb)
        return { tx ("Volume alto na média do último minuto. Abaixe os monitores."), Mood::danger };
    if (breakDue)
        return { tx ("Hora da pausa: 10 minutos em silêncio. Seu ouvido volta mais preciso para a mix."), Mood::warn };
    if (dose >= 0.8)
        return { tx ("Dose do dia acima de 80%. Reduza o volume e planeje terminar."), Mood::warn };
    if (fresh && now > pausa::kIdealHighDb + 1.0f)
        return { tx ("Acima da faixa ideal de mix. Mais volume engana o ouvido e cansa mais rápido."), Mood::warn };
    if (! fresh)
        return { tx ("Sem áudio chegando. Dê play na DAW (coloque o Pausa no fim do master)."), Mood::info };
    if (now < pausa::kIdealLowDb - 8.0f)
        return { tx ("Volume baixo. Ótimo para conferir equilíbrio e descansar o ouvido."), Mood::ok };
    return { tx ("Ouvidos ok. Volume na faixa ideal de mix."), Mood::ok };
}

// ============================================================================ paint
void MeiaNoitePausaEditor::paint (juce::Graphics& g)
{
    mn::drawBackground (g, getLocalBounds());
    mn::drawHeader (g, getLocalBounds().removeFromTop (78), "MEIA NOITE PAUSA", "v1.0");

    for (auto r : { doseArea, levelArea, controlsArea })
        mn::drawPanel (g, r.toFloat());

    drawDose (g, doseArea.toFloat());
    drawLevel (g, levelArea.toFloat());

    // --- tiles ---
    const float l1 = shared.level1Min.load();
    const double dose = shared.dose.load();
    juce::String remaining, remainingSub;
    if (dose >= 1.0)            { remaining = tx ("ESGOTADO"); remainingSub = tx ("dose do dia em 100%"); }
    else if (! shared.levelsFresh()) { remaining = tx ("—"); remainingSub = tx ("sem áudio agora"); }
    else
    {
        const double secs = (1.0 - dose) * pausa::allowedSeconds (l1);
        remaining = secs > 24 * 3600 ? tx ("+ DE 24 H") : formatDuration (secs).toUpperCase();
        remainingSub = tx ("no volume do último minuto");
    }

    const bool listening = shared.isListening();
    const double runSecs = listening ? (pausa::Shared::nowMs() - shared.listeningRunStartMs()) / 1000.0 : 0.0;
    const double reminderSecs = shared.reminderMinutes.load() * 60.0;

    auto tiles = tilesArea.toFloat();
    const float gap = 12.0f, tw = (tiles.getWidth() - 2 * gap) / 3.0f;
    drawTile (g, tiles.removeFromLeft (tw), "TEMPO RESTANTE", remaining, remainingSub,
              -1.0f, dose >= 1.0);
    tiles.removeFromLeft (gap);
    drawTile (g, tiles.removeFromLeft (tw), tx ("SEM PAUSA HÁ"),
              listening ? formatDuration (runSecs).toUpperCase() : tx ("EM PAUSA"),
              tx ("lembrete a cada ") + juce::String (shared.reminderMinutes.load()) + " min",
              (float) juce::jlimit (0.0, 1.0, runSecs / reminderSecs), listening && runSecs >= reminderSecs);
    tiles.removeFromLeft (gap);
    drawTile (g, tiles, "ESCUTA HOJE", formatDuration (shared.listenSecondsToday.load()).toUpperCase(),
              shared.peakToday.load() > 0 ? tx ("pico de ") + formatDb (shared.peakToday.load()) + " dBA" : tx ("pico: —"),
              -1.0f, false);

    // --- legendas dos controles ---
    mn::drawCaption (g, calibCaption, tx ("CALIBRAÇÃO"));
    mn::drawCaption (g, reminderCaption, "LEMBRETE");

    g.setFont (mn::body (11.5f));
    g.setColour (shared.calibrated.load() ? cream.withAlpha (0.6f) : warnColour);
    g.drawFittedText (shared.calibrated.load()
                          ? tx ("Calibrado: ruído de −20 dBFS = ") + formatDb (shared.calibDbA.load()) + " dBA"
                          : tx ("Sem calibração: valores estimados. Clique em CALIBRAR."),
                      calibNote, juce::Justification::centredLeft, 2);

    drawStatus (g, statusArea.toFloat());
}

void MeiaNoitePausaEditor::drawDose (juce::Graphics& g, juce::Rectangle<float> area)
{
    const double dose = shared.dose.load();
    auto r = area.reduced (24.0f);

    g.setColour (gold);
    g.setFont (mn::title (20.0f).withExtraKerningFactor (0.06f));
    g.drawText ("DOSE DO DIA", r.removeFromTop (24.0f), juce::Justification::centred);

    auto foot = r.removeFromBottom (34.0f);
    g.setFont (mn::body (11.0f));
    g.setColour (cream.withAlpha (0.45f));
    g.drawFittedText (tx ("Critério NIOSH: 85 dBA por 8 h = 100%.\nCada +3 dB corta o tempo pela metade."),
                      foot.toNearestInt(), juce::Justification::centred, 2, 1.0f);

    const float size = juce::jmin (r.getWidth(), r.getHeight()) - 10.0f;
    auto ringArea = r.withSizeKeepingCentre (size, size);
    const auto c = ringArea.getCentre();
    const float stroke = 14.0f;
    const float radius = size * 0.5f - stroke;
    const float start = 0.0f, full = juce::MathConstants<float>::twoPi;

    // trilho e marcas de 25 %
    juce::Path trackP;
    trackP.addCentredArc (c.x, c.y, radius, radius, 0.0f, start, start + full, true);
    g.setColour (track);
    g.strokePath (trackP, juce::PathStrokeType (stroke));
    for (int i = 0; i < 4; ++i)
    {
        const float a = start + full * i / 4.0f;
        g.setColour (dark.withAlpha (0.9f));
        g.drawLine ({ c.getPointOnCircumference (radius - stroke * 0.5f, a), c.getPointOnCircumference (radius + stroke * 0.5f, a) }, 2.0f);
    }

    // arco de dose (primeira volta) e excesso (segunda volta, por dentro)
    const float frac = (float) juce::jlimit (0.0, 1.0, dose);
    const juce::Colour arcColour = dose >= 1.0 ? dangerColour : dose >= 0.8 ? warnColour : gold;
    if (frac > 0.0005f)
    {
        juce::Path p;
        p.addCentredArc (c.x, c.y, radius, radius, 0.0f, start, start + full * frac, true);
        g.setColour (arcColour.withAlpha (0.16f));
        g.strokePath (p, juce::PathStrokeType (stroke * 2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (arcColour);
        g.strokePath (p, juce::PathStrokeType (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        const auto tip = c.getPointOnCircumference (radius, start + full * frac);
        g.setColour (cream);
        g.fillEllipse (tip.x - 4.5f, tip.y - 4.5f, 9.0f, 9.0f);
    }
    if (dose > 1.0)
    {
        const float over = (float) juce::jlimit (0.0, 1.0, dose - 1.0);
        const float r2 = radius - stroke * 1.6f;
        juce::Path p;
        p.addCentredArc (c.x, c.y, r2, r2, 0.0f, start, start + full * juce::jmax (over, 0.01f), true);
        g.setColour (dangerColour.withAlpha (0.55f + 0.45f * pulse));
        g.strokePath (p, juce::PathStrokeType (stroke * 0.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // centro
    const float inner = radius - stroke * 2.4f;
    auto centre = juce::Rectangle<float> (c.x - inner, c.y - inner, inner * 2, inner * 2);
    const int pct = (int) std::floor (dose * 100.0 + 1e-6);
    g.setColour (dose >= 1.0 ? dangerColour : cream);
    g.setFont (mn::title (inner * 0.78f));
    g.drawText (juce::String (pct) + "%", centre.withTrimmedBottom (inner * 0.25f), juce::Justification::centred);

    g.setColour (cream.withAlpha (0.55f));
    g.setFont (mn::bodySemi (11.0f).withExtraKerningFactor (0.18f));
    const juce::String sub = dose < 0.5 ? tx ("TRANQUILO") : dose < 0.8 ? tx ("ATENÇÃO") : dose < 1.0 ? tx ("PERTO DO LIMITE") : tx ("ACIMA DO LIMITE");
    g.drawText (sub, centre.withTrimmedTop (inner * 1.18f).withHeight (16.0f), juce::Justification::centred);
}

void MeiaNoitePausaEditor::drawLevel (juce::Graphics& g, juce::Rectangle<float> area)
{
    auto r = area.reduced (22.0f, 16.0f);
    const bool fresh = shared.levelsFresh();
    const float now = shared.levelNow.load(), l1 = shared.level1Min.load();

    auto top = r.removeFromTop (62.0f);
    auto left = top.removeFromLeft (260.0f);
    g.setColour (gold);
    g.setFont (mn::title (20.0f).withExtraKerningFactor (0.06f));
    g.drawText (tx ("NÍVEL AGORA"), left.removeFromTop (22.0f), juce::Justification::topLeft);

    g.setColour (cream);
    g.setFont (mn::title (44.0f));
    const juce::String big = fresh ? formatDb (now) : tx ("—");
    g.drawText (big, left, juce::Justification::bottomLeft);
    const float bigW = juce::GlyphArrangement::getStringWidth (mn::title (44.0f), big);
    g.setColour (cream.withAlpha (0.55f));
    g.setFont (mn::bodySemi (13.0f));
    g.drawText (shared.calibrated.load() ? tx ("dBA") : tx ("dBA  (estimado)"),
                left.withTrimmedLeft (bigW + 8.0f).withTrimmedBottom (6.0f), juce::Justification::bottomLeft);

    g.setFont (mn::body (12.0f));
    g.setColour (cream.withAlpha (0.6f));
    g.drawText (tx ("média de 1 min: ") + (fresh ? formatDb (l1) + " dBA" : tx ("—")),
                top.removeFromTop (31.0f), juce::Justification::bottomRight);
    g.drawText (! shared.leaderActive() ? tx ("aguardando áudio")
                : proc.isMeasuring()    ? tx ("medindo nesta instância")
                                        : tx ("outra instância do Pausa está medindo"),
                top, juce::Justification::topRight);

    // barra
    r.removeFromTop (14.0f);
    auto bar = r.removeFromTop (18.0f);
    auto xFor = [&] (float db) { return bar.getX() + bar.getWidth() * (juce::jlimit (kMeterMin, kMeterMax, db) - kMeterMin) / (kMeterMax - kMeterMin); };

    g.setColour (track);
    g.fillRoundedRectangle (bar, 4.0f);

    // faixa ideal
    auto ideal = bar.withX (xFor (pausa::kIdealLowDb)).withRight (xFor (pausa::kIdealHighDb));
    g.setColour (okColour.withAlpha (0.22f));
    g.fillRect (ideal);

    if (fresh && now > kMeterMin)
    {
        auto fill = bar.withRight (xFor (now));
        const juce::Colour fc = now > pausa::kCriterionDb ? dangerColour : now > pausa::kIdealHighDb ? warnColour : gold;
        g.setColour (fc);
        g.fillRoundedRectangle (fill, 4.0f);
        // marcador da media de 1 min
        const float mx = xFor (l1);
        g.setColour (cream);
        g.fillRect (mx - 1.0f, bar.getY() - 4.0f, 2.0f, bar.getHeight() + 8.0f);
    }

    // linha do limite 85
    const float lx = xFor ((float) pausa::kCriterionDb);
    g.setColour (dangerColour.withAlpha (0.85f));
    g.fillRect (lx - 0.75f, bar.getY() - 3.0f, 1.5f, bar.getHeight() + 6.0f);

    // escala
    auto scale = r.removeFromTop (20.0f);
    g.setFont (mn::body (10.5f));
    for (int db = 40; db <= 100; db += 10)
    {
        g.setColour (cream.withAlpha (0.4f));
        g.drawText (juce::String (db), juce::Rectangle<float> (xFor ((float) db) - 20.0f, scale.getY() + 3.0f, 40.0f, 14.0f),
                    juce::Justification::centred);
    }
    g.setFont (mn::bodySemi (9.5f).withExtraKerningFactor (0.15f));
    g.setColour (okColour.withAlpha (0.9f));
    g.drawText ("FAIXA IDEAL DE MIX", ideal.withY (bar.getY() - 15.0f).withHeight (12.0f).expanded (30.0f, 0.0f), juce::Justification::centred);
    g.setColour (dangerColour);
    g.drawText ("LIMITE 85", juce::Rectangle<float> (lx + 4.0f, bar.getY() - 15.0f, 70.0f, 12.0f), juce::Justification::left);
}

void MeiaNoitePausaEditor::drawTile (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& caption,
                                     const juce::String& value, const juce::String& sub, float progress, bool alert)
{
    mn::drawPanel (g, r);
    if (alert)
    {
        g.setColour (warnColour.withAlpha (0.25f + 0.5f * pulse));
        g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.5f);
    }
    auto in = r.reduced (16.0f, 12.0f);
    mn::drawCaption (g, in.removeFromTop (14.0f).toNearestInt(), caption, juce::Justification::left);
    g.setColour (alert ? warnColour : cream);
    g.setFont (mn::title (30.0f));
    g.drawText (value, in.removeFromTop (38.0f), juce::Justification::left);
    g.setColour (cream.withAlpha (0.5f));
    g.setFont (mn::body (11.0f));
    g.drawText (sub, in.removeFromTop (16.0f), juce::Justification::left);

    if (progress >= 0.0f)
    {
        auto bar = in.removeFromBottom (4.0f);
        g.setColour (track);
        g.fillRoundedRectangle (bar, 2.0f);
        g.setColour (alert ? warnColour : gold);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * progress), 2.0f);
    }
}

void MeiaNoitePausaEditor::drawStatus (juce::Graphics& g, juce::Rectangle<float> r)
{
    const auto st = computeStatus();
    const juce::Colour c = st.mood == Mood::danger ? dangerColour
                         : st.mood == Mood::warn   ? warnColour
                         : st.mood == Mood::info   ? cream.withAlpha (0.8f)
                                                   : okColour;
    g.setColour (c.withAlpha (0.09f));
    g.fillRoundedRectangle (r, 10.0f);
    g.setColour (c.withAlpha (st.mood == Mood::ok || st.mood == Mood::info ? 0.35f : 0.4f + 0.4f * pulse));
    g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.2f);

    auto in = r.reduced (18.0f, 0.0f);
    auto dot = in.removeFromLeft (12.0f).withSizeKeepingCentre (10.0f, 10.0f);
    g.setColour (c);
    g.fillEllipse (dot);
    in.removeFromLeft (12.0f);
    g.setColour (cream);
    g.setFont (mn::bodySemi (14.0f));
    g.drawFittedText (st.text, in.toNearestInt(), juce::Justification::centredLeft, 2);
}

// ============================================================================ layout
void MeiaNoitePausaEditor::resized()
{
    auto r = getLocalBounds().reduced (28, 0);
    r.removeFromTop (102);
    r.removeFromBottom (22);

    statusArea = r.removeFromBottom (56);
    r.removeFromBottom (14);

    doseArea = r.removeFromLeft (380);
    r.removeFromLeft (14);

    levelArea = r.removeFromTop (150);
    r.removeFromTop (12);
    tilesArea = r.removeFromTop (112);
    r.removeFromTop (12);
    controlsArea = r;

    // controles: [calibracao knob | botao + nota]  [lembrete knob | botoes]
    auto c = controlsArea.reduced (16, 12);
    auto leftHalf = c.removeFromLeft (c.getWidth() / 2);
    auto rightHalf = c;

    const int knob = 92;
    auto kcol = leftHalf.removeFromLeft (knob + 8);
    calibCaption = kcol.removeFromTop (16);
    calibKnob.setBounds (kcol.withSizeKeepingCentre (knob, knob));
    leftHalf.removeFromLeft (10);
    leftHalf.removeFromRight (14);
    auto lc = leftHalf.withSizeKeepingCentre (leftHalf.getWidth(), 96);
    calibButton.setBounds (lc.removeFromTop (36));
    lc.removeFromTop (8);
    calibNote = lc;

    auto rcol = rightHalf.removeFromLeft (knob + 8);
    reminderCaption = rcol.removeFromTop (16);
    reminderKnob.setBounds (rcol.withSizeKeepingCentre (knob, knob));
    rightHalf.removeFromLeft (10);
    auto rc = rightHalf.withSizeKeepingCentre (rightHalf.getWidth(), 80);
    breakButton.setBounds (rc.removeFromTop (36));
    rc.removeFromTop (8);
    resetButton.setBounds (rc.removeFromTop (36));
}
