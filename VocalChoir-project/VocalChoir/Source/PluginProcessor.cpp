#include "PluginProcessor.h"

namespace
{
    const int kScaleSize[7] { 7, 7, 7, 7, 5, 5, 12 };
    const int kScales[7][12] = {
        { 0, 2, 4, 5, 7, 9, 11, 0, 0, 0, 0, 0 },   // Major
        { 0, 2, 3, 5, 7, 8, 10, 0, 0, 0, 0, 0 },   // Minor
        { 0, 2, 3, 5, 7, 9, 10, 0, 0, 0, 0, 0 },   // Dorian
        { 0, 2, 4, 5, 7, 9, 10, 0, 0, 0, 0, 0 },   // Mixolydian
        { 0, 2, 4, 7, 9, 0, 0, 0, 0, 0, 0, 0 },    // Pentatonic Major
        { 0, 3, 5, 7, 10, 0, 0, 0, 0, 0, 0, 0 },   // Pentatonic Minor
        { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 }   // Chromatic (fixed semitones)
    };

    int floorDiv (int a, int b)
    {
        int q = a / b;
        if ((a % b != 0) && ((a < 0) != (b < 0))) --q;
        return q;
    }

    juce::AudioProcessorValueTreeState::ParameterLayout makeLayout()
    {
        using F = juce::AudioParameterFloat;
        using I = juce::AudioParameterInt;
        using C = juce::AudioParameterChoice;
        using R = juce::NormalisableRange<float>;

        juce::AudioProcessorValueTreeState::ParameterLayout l;

        l.add (std::make_unique<C> (juce::ParameterID { "key", 1 }, "Key",
               juce::StringArray { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, 4));
        l.add (std::make_unique<C> (juce::ParameterID { "scale", 1 }, "Scale",
               juce::StringArray { "Major", "Minor", "Dorian", "Mixolydian", "Pentatonic Major",
                                   "Pentatonic Minor", "Chromatic (fixed semitones)" }, 0));

        // degree: steps along the scale (2 = a third above, 4 = a fifth above, 7 = octave above)
        const int   defDeg[4] { 2, 4, -2, 7 };
        const float defLvl[4] { 0.35f, 0.30f, 0.30f, 0.15f };
        for (int i = 0; i < 4; ++i)
        {
            const auto n = juce::String (i + 1);
            l.add (std::make_unique<I> (juce::ParameterID { "deg" + n, 1 }, "Voice " + n + " Degree", -7, 7, defDeg[i]));
            l.add (std::make_unique<F> (juce::ParameterID { "lvl" + n, 1 }, "Voice " + n + " Level",
                                        R (0.0f, 1.0f, 0.001f), defLvl[i]));
        }

        l.add (std::make_unique<F> (juce::ParameterID { "drift", 1 },  "Choir Drift",   R (0.0f, 1.0f, 0.001f), 0.5f));
        l.add (std::make_unique<F> (juce::ParameterID { "double", 1 }, "Double Amount", R (0.0f, 1.0f, 0.001f), 0.5f));
        l.add (std::make_unique<F> (juce::ParameterID { "spread", 1 }, "Double Spread", R (0.0f, 1.0f, 0.001f), 0.6f));
        l.add (std::make_unique<F> (juce::ParameterID { "width", 1 },  "Stereo Width",  R (0.0f, 1.0f, 0.001f), 1.0f));
        l.add (std::make_unique<F> (juce::ParameterID { "tone", 1 },   "Tone (Hz)",     R (2000.0f, 20000.0f, 1.0f, 0.5f), 9000.0f));
        l.add (std::make_unique<F> (juce::ParameterID { "mix", 1 },    "Mix",           R (0.0f, 1.0f, 0.001f), 0.5f));
        l.add (std::make_unique<F> (juce::ParameterID { "out", 1 },    "Output (dB)",   R (-12.0f, 12.0f, 0.1f), 0.0f));

        return l;
    }
}

VocalChoirProcessor::VocalChoirProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", makeLayout())
{
}

void VocalChoirProcessor::prepareToPlay (double sampleRate, int)
{
    sr = sampleRate;
    const float fs = (float) sr;

    delay.prepare ((int) (sr * 0.25));

    yinW      = (int) (0.023f * fs);
    yinTauMin = juce::jmax (2, (int) (fs / 900.0f));
    yinTauMax = (int) (fs / 75.0f);
    hop       = juce::jmax (64, (int) (0.010f * fs));
    hopCount  = 0;
    holdSamples = (int) (0.12f * fs);
    voicedHold = 0;
    voicedGain = 0.0f;

    xbuf.assign ((size_t) (yinW + yinTauMax + 4), 0.0f);
    dbuf.assign ((size_t) (yinTauMax + 4), 1.0f);

    for (int i = 0; i < kVoices; ++i) { tgtSemis[i] = 0.0f; curSemis[i] = 0.0f; }
    lpTone[0] = lpTone[1] = lpLow[0] = lpLow[1] = 0.0f;
}

bool VocalChoirProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainInputChannelSet()  == juce::AudioChannelSet::stereo()
        && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

// YIN pitch detection on the mono input history. Returns false when unvoiced.
bool VocalChoirProcessor::detectPitch (float& freqHz)
{
    const int total = yinW + yinTauMax;
    for (int k = 0; k < total; ++k)
        xbuf[(size_t) k] = delay.tap (total - 1 - k);

    float energy = 0.0f;
    for (int j = 0; j < yinW; ++j)
        energy += xbuf[(size_t) j] * xbuf[(size_t) j];
    energy /= (float) yinW;
    if (energy < 1.0e-5f)
        return false;

    // difference function
    for (int tau = 1; tau <= yinTauMax; ++tau)
    {
        float sum = 0.0f;
        for (int j = 0; j < yinW; j += 2)
        {
            const float d = xbuf[(size_t) j] - xbuf[(size_t) (j + tau)];
            sum += d * d;
        }
        dbuf[(size_t) tau] = sum;
    }

    // cumulative mean normalised difference
    float running = 0.0f;
    dbuf[0] = 1.0f;
    for (int tau = 1; tau <= yinTauMax; ++tau)
    {
        running += dbuf[(size_t) tau];
        dbuf[(size_t) tau] = running > 1.0e-12f ? dbuf[(size_t) tau] * (float) tau / running : 1.0f;
    }

    int best = -1;
    for (int tau = yinTauMin; tau < yinTauMax; ++tau)
    {
        if (dbuf[(size_t) tau] < 0.15f)
        {
            while (tau + 1 < yinTauMax && dbuf[(size_t) (tau + 1)] < dbuf[(size_t) tau])
                ++tau;
            best = tau;
            break;
        }
    }
    if (best < 0)
        return false;

    float tauF = (float) best;
    if (best > 1 && best < yinTauMax)
    {
        const float a = dbuf[(size_t) (best - 1)], b = dbuf[(size_t) best], c = dbuf[(size_t) (best + 1)];
        const float denom = a - 2.0f * b + c;
        if (std::abs (denom) > 1.0e-9f)
            tauF += 0.5f * (a - c) / denom;
    }

    freqHz = (float) sr / tauF;
    return freqHz > 70.0f && freqHz < 1000.0f;
}

// Semitone shift needed to land "degrees" scale-steps away from the sung note
int VocalChoirProcessor::harmonySemis (float midiNote, int key, int scaleIdx, int degrees)
{
    const int N = kScaleSize[scaleIdx];
    const int* S = kScales[scaleIdx];

    const int r = (int) std::lround (midiNote);
    const int rel = r - key;
    int oct = floorDiv (rel, 12);
    const int pc = rel - 12 * oct;

    int idx = 0;
    int bestDist = std::abs (S[0] - pc);
    for (int k = 1; k < N; ++k)
    {
        const int dist = std::abs (S[k] - pc);
        if (dist < bestDist) { bestDist = dist; idx = k; }
    }
    if (std::abs (12 - pc) < bestDist) { idx = 0; oct += 1; }

    const int srcDegree = oct * N + idx;
    const int srcSemi   = oct * 12 + S[idx];

    const int tgtDegree = srcDegree + degrees;
    const int tOct = floorDiv (tgtDegree, N);
    const int tIdx = tgtDegree - tOct * N;
    const int tgtSemi = tOct * 12 + S[tIdx];

    return tgtSemi - srcSemi;
}

void VocalChoirProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    float* left  = buffer.getWritePointer (0);
    float* right = buffer.getWritePointer (1);

    auto get = [this] (const char* id) { return apvts.getRawParameterValue (id)->load(); };
    auto getN = [this] (const juce::String& id) { return apvts.getRawParameterValue (id)->load(); };

    const int   key      = (int) get ("key");
    const int   scaleIdx = juce::jlimit (0, 6, (int) get ("scale"));
    const float drift    = get ("drift");
    const float dblAmt   = get ("double");
    const float spread   = get ("spread");
    const float width    = get ("width");
    const float toneHz   = get ("tone");
    const float mix      = get ("mix");
    const float outGain  = juce::Decibels::decibelsToGain (get ("out"));

    int   deg[kVoices];
    float lvl[kVoices];
    for (int i = 0; i < kVoices; ++i)
    {
        deg[i] = (int) getN ("deg" + juce::String (i + 1));
        lvl[i] = getN ("lvl" + juce::String (i + 1));
    }

    const float fs = (float) sr;
    const float twoPi = juce::MathConstants<float>::twoPi;

    // doubler settings
    const float baseMs[kDouble]  { 11.0f, 17.0f, 23.0f, 29.0f };
    const float lfoHz[kDouble]   { 0.37f, 0.53f, 0.71f, 0.89f };
    const float panSide[kDouble] { -1.0f, 1.0f, -0.6f, 0.6f };
    const float modDepthMs = 0.8f + 2.2f * spread;
    const float spreadScale = 0.6f + 0.8f * spread;

    // harmony settings
    const float windowSamples = 0.04f * fs;
    const float harmOffsetMs[kVoices] { 12.0f, 16.0f, 20.0f, 24.0f };
    const float vibHz[kVoices]        { 0.41f, 0.57f, 0.73f, 0.89f };
    const float harmPan[kVoices]      { -1.0f, 1.0f, -0.5f, 0.5f };
    const float vibAmt = drift * 0.12f;                      // semitones (about 12 cents max)

    const float glideCoef = 1.0f - std::exp (-1.0f / (0.025f * fs));
    const float gainCoef  = 1.0f - std::exp (-1.0f / (0.02f * fs));

    const float aTone = std::exp (-twoPi * toneHz / fs);
    const float aLow  = std::exp (-twoPi * 150.0f / fs);

    for (int n = 0; n < numSamples; ++n)
    {
        const float dryL = left[n];
        const float dryR = right[n];
        delay.push (0.5f * (dryL + dryR));

        // --- pitch tracking, once per hop ---
        if (++hopCount >= hop)
        {
            hopCount = 0;
            float f = 0.0f;
            if (detectPitch (f))
            {
                const float midi = 69.0f + 12.0f * std::log2 (f / 440.0f);
                for (int h = 0; h < kVoices; ++h)
                    tgtSemis[h] = (float) harmonySemis (midi, key, scaleIdx, deg[h]);
                voicedHold = holdSamples;
            }
            else if (voicedHold > 0)
            {
                voicedHold -= hop;
            }
        }

        voicedGain += ((voicedHold > 0 ? 1.0f : 0.0f) - voicedGain) * gainCoef;

        float wetL = 0.0f, wetR = 0.0f;

        // --- Doubler ---
        for (int v = 0; v < kDouble; ++v)
        {
            lfoPhase[v] += lfoHz[v] / fs;
            lfoPhase[v] -= std::floor (lfoPhase[v]);

            const float modMs = std::sin (twoPi * lfoPhase[v]) * modDepthMs;
            const float d = (baseMs[v] * spreadScale + modMs) * 0.001f * fs;
            const float s = delay.read (juce::jmax (1.0f, d)) * dblAmt * 0.5f;

            const float pan = panSide[v] * width;
            wetL += s * std::sqrt (0.5f * (1.0f - pan));
            wetR += s * std::sqrt (0.5f * (1.0f + pan));
        }

        // --- Scale-aware harmony choir ---
        for (int h = 0; h < kVoices; ++h)
        {
            curSemis[h] += (tgtSemis[h] - curSemis[h]) * glideCoef;

            if (lvl[h] <= 0.0001f || voicedGain < 0.001f)
                continue;

            vibPhase[h] += vibHz[h] / fs;
            vibPhase[h] -= std::floor (vibPhase[h]);
            const float semis = curSemis[h] + std::sin (twoPi * vibPhase[h]) * vibAmt;
            const float ratio = std::exp2 (semis / 12.0f);

            harmPhase[h] += (1.0f - ratio) / windowSamples;
            harmPhase[h] -= std::floor (harmPhase[h]);

            float p2 = harmPhase[h] + 0.5f;
            if (p2 >= 1.0f) p2 -= 1.0f;

            const float off = harmOffsetMs[h] * 0.001f * fs;
            const float d1 = off + harmPhase[h] * windowSamples;
            const float d2 = off + p2 * windowSamples;
            const float g1 = 0.5f - 0.5f * std::cos (twoPi * harmPhase[h]);
            const float g2 = 0.5f - 0.5f * std::cos (twoPi * p2);

            const float s = (delay.read (d1) * g1 + delay.read (d2) * g2) * lvl[h] * 0.7f * voicedGain;

            const float pan = harmPan[h] * width;
            wetL += s * std::sqrt (0.5f * (1.0f - pan));
            wetR += s * std::sqrt (0.5f * (1.0f + pan));
        }

        // --- wet filtering ---
        float wet[2] { wetL, wetR };
        for (int c = 0; c < 2; ++c)
        {
            lpLow[c] = (1.0f - aLow) * wet[c] + aLow * lpLow[c];
            const float x = wet[c] - lpLow[c];
            lpTone[c] = (1.0f - aTone) * x + aTone * lpTone[c];
            wet[c] = lpTone[c];
        }

        left[n]  = (dryL + wet[0] * mix * 2.0f) * outGain;
        right[n] = (dryR + wet[1] * mix * 2.0f) * outGain;
    }
}

juce::AudioProcessorEditor* VocalChoirProcessor::createEditor()
{
    return new juce::GenericAudioProcessorEditor (*this);
}

void VocalChoirProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void VocalChoirProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new VocalChoirProcessor();
}
