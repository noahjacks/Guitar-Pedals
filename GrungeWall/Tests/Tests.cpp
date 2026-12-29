// Checks the real plugin using plucked-string power chords (Karplus-Strong).
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include <cstdio>
#include <complex>
#include <map>
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();
static int failures = 0;
static void check (bool ok, const juce::String& w) { std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", w.toRawUTF8()); failures += ! ok; }
using Set = std::map<juce::String, float>;
using Audio = std::vector<float>;
static Audio guitar (double fs, double secs)
{
    Audio out ((size_t) (fs * secs)); juce::Random r (5);
    const double chords[][3] { { 110, 164.8, 220 }, { 87.3, 130.8, 174.6 }, { 130.8, 196, 261.6 }, { 98, 146.8, 196 } };
    const size_t beat = (size_t) (fs * 0.6);
    for (size_t c = 0; c * beat < out.size(); ++c) for (int s = 0; s < 3; ++s)
    {
        const double per = fs / chords[c % 4][s] - 0.5; const size_t N = (size_t) per; const float f = (float) (per - (double) N);
        Audio d (N + 1); float lp = 0; for (auto& v : d) { lp += 0.35f * ((r.nextFloat() * 2 - 1) - lp); v = lp; }
        float last = 0, prev = 0; size_t p = 0, start = c * beat + (size_t) (s * fs * 0.004);
        for (size_t i = start; i < out.size() && i < (c + 1) * beat; ++i)
        { const float y = d[p]; const float z = y + f * (last - y); last = y; d[p] = 0.997f * 0.5f * (z + prev); prev = z; p = (p + 1) % N;
          const float edge = juce::jmin (1.0f, (float) ((c + 1) * beat - i) / 400.0f); out[i] += 0.25f * y * edge; }
    }
    return out;
}
struct Out { Audio l, r; int latency = 0; };
static Out run (const Audio& x, double fs, const Set& set, int block = 512, int outs = 2)
{
    std::unique_ptr<juce::AudioProcessor> p (createPluginFilter());
    juce::AudioProcessor::BusesLayout lay; lay.inputBuses.add (juce::AudioChannelSet::mono()); lay.outputBuses.add (juce::AudioChannelSet::canonicalChannelSet (outs));
    if (! p->setBusesLayout (lay)) check (false, "layout");
    for (auto* q : p->getParameters()) if (auto* a = dynamic_cast<juce::RangedAudioParameter*> (q)) if (set.count (a->paramID)) a->setValueNotifyingHost (a->convertTo0to1 (set.at (a->paramID)));
    p->setRateAndBufferSizeDetails (fs, 512); p->prepareToPlay (fs, 512);
    Out o { x, Audio (x.size()), p->getLatencySamples() }; juce::MidiBuffer m;
    for (size_t i = 0; i < x.size(); i += (size_t) block)
    { float* d[] { o.l.data() + i, o.r.data() + i }; juce::AudioBuffer<float> b (d, outs, (int) juce::jmin ((size_t) block, x.size() - i)); p->processBlock (b, m); }
    return o;
}
static double rms (const Audio& v, size_t a = 0, size_t b = 0) { if (! b) b = v.size(); double s = 0; for (size_t i = a; i < b; ++i) s += (double) v[i] * v[i]; return std::sqrt (s / (double) (b - a)); }
static double corr (const Audio& a, const Audio& b) { double ab = 0, aa = 0, bb = 0; for (size_t i = 0; i < a.size(); ++i) { ab += a[i] * b[i]; aa += a[i] * a[i]; bb += b[i] * b[i]; } return ab / std::sqrt (aa * bb + 1e-20); }
static double db (double v) { return 20 * std::log10 (v + 1e-12); }
static double tone (const Audio& v, double fs, double hz) { std::complex<double> z; const size_t s = v.size() / 4, n = v.size() / 2; for (size_t i = 0; i < n; ++i) z += (double) v[s + i] * (0.5 - 0.5 * std::cos (6.283185307 * (double) i / (double) n)) * std::polar (1.0, -6.283185307 * hz * (double) i / fs); return std::abs (z) * 4 / (double) n; }
static void wav (const char* dir, const char* name, const Audio& l, const Audio& r, double fs)
{
    juce::File f = juce::File (dir).getChildFile (name); f.deleteFile(); juce::MemoryOutputStream d; const int n = (int) l.size();
    d.write ("RIFF", 4); d.writeInt (36 + n * 4); d.write ("WAVEfmt ", 8); d.writeInt (16); d.writeShort (1); d.writeShort (2); d.writeInt ((int) fs); d.writeInt ((int) fs * 4); d.writeShort (4); d.writeShort (16); d.write ("data", 4); d.writeInt (n * 4);
    for (int i = 0; i < n; ++i) for (float v : { l[(size_t) i], r[(size_t) i] }) d.writeShort ((short) juce::roundToInt (32767 * juce::jlimit (-1.0f, 1.0f, v)));
    f.replaceWithData (d.getData(), d.getDataSize());
}
int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui; const double fs = 44100; const auto x = guitar (fs, 4.8);
    auto only = [] (const char* id) { Set s { { "boogie", 0 }, { "pedal", 0 }, { "fuzz", 0 }, { "clean", 0 }, { "gate", 0 } }; s[id] = 100; return s; };
    const auto full = run (x, fs, {});
    check (full.latency < 20, "latency " + juce::String (full.latency) + " samples");
    const double wide = corr (full.l, full.r), monoed = [&] { Audio m (x.size()); for (size_t i = 0; i < m.size(); ++i) m[i] = 0.5f * (full.l[i] + full.r[i]); return db (rms (m)) - 0.5 * (db (rms (full.l)) + db (rms (full.r))); }();
    check (wide < 0.7, "left and right differ: correlation " + juce::String (wide, 2));
    check (monoed > -4, "mono fold-down loses " + juce::String (-monoed, 1) + " dB");
    check (std::abs (db (rms (full.l)) - db (rms (full.r))) < 2, "left/right balance " + juce::String (db (rms (full.l)) - db (rms (full.r)), 1) + " dB");
    { auto w0 = run (x, fs, { { "width", 0 } }); check (corr (w0.l, w0.r) > 0.9999, "width 0 is mono"); }
    for (auto id : { "boogie", "pedal", "fuzz", "clean" }) { auto o = run (x, fs, only (id)); std::printf ("      %-7s alone: %.1f dBFS, L/R correlation %.2f\n", id, db (rms (o.l)), corr (o.l, o.r)); }
    { auto a = run (x, fs, only ("boogie")), b = run (x, fs, only ("pedal")), c = run (x, fs, only ("fuzz")); auto rs = only ("pedal"); rs["rat"] = 1; auto d = run (x, fs, rs); check (corr (a.l, b.l) < 0.9 && corr (a.l, c.l) < 0.9 && corr (b.l, d.l) < 0.97, "voices differ: " + juce::String (corr (a.l, b.l), 2) + ", " + juce::String (corr (a.l, c.l), 2) + ", DS-1/Rat " + juce::String (corr (b.l, d.l), 3)); }
    { float peak = 0; bool ok = true; Audio y = x; for (auto& v : y) v *= 20; y[9000] = NAN; y[9001] = INFINITY; auto o = run (y, fs, { { "drive", 100 }, { "output", 0 }, { "tone", 100 }, { "boogie", 100 }, { "fuzz", 100 } }); for (auto* c : { &o.l, &o.r }) for (float v : *c) { ok &= std::isfinite (v); peak = juce::jmax (peak, std::abs (v)); } check (ok && peak <= 1.0f, "extreme input stays under 0 dBFS, peak " + juce::String (peak, 3)); }
    { Audio h ((size_t) fs * 2); juce::Random r (2); for (size_t i = 0; i < h.size(); ++i) h[i] = 0.0008f * (float) std::sin (6.2831853 * 60 * (double) i / fs) + 0.0002f * (r.nextFloat() - 0.5f); auto on = run (h, fs, {}), off = run (h, fs, { { "gate", 0 } }); const double g1 = db (rms (on.l, 44100)), g0 = db (rms (off.l, 44100)); check (g1 < -90 && g0 > -70, "gate: idle hum " + juce::String (g0, 0) + " -> " + juce::String (g1, 0) + " dBFS"); }
    { auto a = run (x, fs, {}, 512), b = run (x, fs, {}, 37), c = run (x, fs, {}, 2048); double e = 0; for (size_t i = 0; i < x.size(); ++i) e = juce::jmax (e, (double) std::abs (a.l[i] - b.l[i]), (double) std::abs (a.l[i] - c.l[i])); check (e < 0.01, "same result for any buffer size, difference " + juce::String (e, 5)); }
    { // Aliasing: with one steady note in, anything between its harmonics below 6 kHz is digital junk.
      Audio s ((size_t) fs * 3); const double f0 = 1244.5; for (size_t i = 0; i < s.size(); ++i) s[i] = 0.2f * (float) std::sin (6.283185307 * f0 * (double) i / fs);
      for (auto id : { "boogie", "pedal", "fuzz" }) { auto k = only (id); k["tight"] = 100; auto o = run (s, fs, k); const int N = 65536; juce::dsp::FFT fft (16); Audio d ((size_t) N * 2); for (int i = 0; i < N; ++i) d[(size_t) i] = o.l[(size_t) (40000 + i)] * (float) (0.5 - 0.5 * std::cos (6.283185307 * i / N)); fft.performRealOnlyForwardTransform (d.data(), true); double junk = 0, note = 0; for (int b = 1; b * fs / N < 6000; ++b) { const double f = b * fs / N, p = d[(size_t) (2 * b)] * d[(size_t) (2 * b)] + d[(size_t) (2 * b + 1)] * d[(size_t) (2 * b + 1)]; if (f < 60) continue; (std::abs (f - f0 * std::round (f / f0)) < 100 && f > f0 / 2 ? note : junk) += p; } const double level = 0.5 * db (junk / note); check (level < -40, juce::String (id) + " aliasing " + juce::String (level, 0) + " dB relative to the note"); } }
    for (double r : { 44100.0, 48000.0, 96000.0, 192000.0 }) { auto g = guitar (r, 2); const auto t = juce::Time::getMillisecondCounterHiRes(); auto o = run (g, r, {}, 128); const auto ms = juce::Time::getMillisecondCounterHiRes() - t; check (rms (o.l) > 0.03 && ms < 1000, juce::String (r) + " Hz: " + juce::String (db (rms (o.l)), 1) + " dBFS, CPU " + juce::String (ms / 20, 0) + "%"); }
    { auto o = run (x, fs, {}, 512, 1); check (rms (o.l) > 0.03, "mono output works"); }
    if (argc > 1) { wav (argv[1], "demo_dry.wav", x, x, fs); wav (argv[1], "demo_wall.wav", full.l, full.r, fs); auto one = run (x, fs, [&] { auto s = only ("boogie"); s["width"] = 0; s["tight"] = 100; return s; }()); wav (argv[1], "demo_one_amp.wav", one.l, one.r, fs);
        std::unique_ptr<juce::AudioProcessor> p (createPluginFilter()); { std::unique_ptr<juce::AudioProcessorEditor> e (p->createEditorIfNeeded()); auto img = e->createComponentSnapshot (e->getLocalBounds(), true, 2); juce::File f = juce::File (argv[1]).getChildFile ("ui.png"); f.deleteFile(); juce::FileOutputStream os (f); juce::PNGImageFormat().writeImageToStream (img, os); } }
    std::printf ("%d failure(s)\n", failures); return failures != 0;
}
