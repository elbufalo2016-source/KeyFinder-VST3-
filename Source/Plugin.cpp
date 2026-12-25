#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
using namespace juce;

static const char* NOTES[] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
// Tonalidad: 0-11 mayor, 12-23 menor
static String keyName(int k) { return k < 0 ? String("?") : String(NOTES[k % 12]) + (k < 12 ? " mayor" : " menor"); }
static int relativeKey(int k) { return k < 12 ? 12 + (k + 9) % 12 : (k + 3) % 12; }

// Lee la tonalidad del nombre: "Piano_Cm_90.wav", "Bass F# minor.wav"
static int keyFromName(const String& name)
{
    auto t = StringArray::fromTokens(name, " _-()[].", "");
    for (int i = t.size(); --i >= 0;)
    {
        auto s = t[i];
        if (s.isEmpty() || s[0] < 'A' || s[0] > 'G') continue;
        const int base[] = {9, 11, 0, 2, 4, 5, 7};
        int note = base[s[0] - 'A'];
        auto rest = s.substring(1);
        if (rest.startsWithChar('#'))      { ++note; rest = rest.substring(1); }
        else if (rest.startsWithChar('b')) { --note; rest = rest.substring(1); }
        if (rest.isEmpty()) rest = t[i + 1];   // "C minor"
        auto r = rest.toLowerCase();
        note = (note + 12) % 12;
        if (r == "m" || r == "min" || r == "minor") return note + 12;
        if (r == "maj" || r == "major" || s.length() <= 2) return note;
    }
    return -1;
}

class Proc : public AudioProcessor
{
public:
    Proc() : AudioProcessor(BusesProperties().withInput("In", AudioChannelSet::stereo(), true)
                                             .withOutput("Out", AudioChannelSet::stereo(), true))
    { formats.registerBasicFormats(); thread.startThread(); resetAnalysis(); }
    ~Proc() override { transport.setSource(nullptr); }

    void prepareToPlay(double sr, int block) override
    { rate = sr; pos = 0; temp.setSize(2, block); transport.prepareToPlay(block, sr); }
    void releaseResources() override { transport.releaseResources(); }

    void processBlock(AudioBuffer<float>& buf, MidiBuffer&) override
    {
        ScopedNoDenormals nd;
        const int n = buf.getNumSamples(), ch = buf.getNumChannels();
        if (ch == 0) return;
        for (int i = 0; i < n; ++i)
        {
            fifo[pos] = 0.5f * (buf.getSample(0, i) + buf.getSample(ch > 1 ? 1 : 0, i));
            if (++pos == size) { analyse(); pos = 0; }
        }
        temp.setSize(2, n, false, false, true);
        AudioSourceChannelInfo info(&temp, 0, n);
        transport.getNextAudioBlock(info);   // vista previa del sample
        for (int c = 0; c < jmin(ch, 2); ++c) buf.addFrom(c, 0, temp, c, 0, n);
    }

    void analyse()
    {
        std::fill(data.begin(), data.end(), 0.0f);
        std::copy(fifo.begin(), fifo.end(), data.begin());
        window.multiplyWithWindowingTable(data.data(), size);
        fft.performFrequencyOnlyForwardTransform(data.data());
        for (int b = 1; b < size / 2; ++b)
        {
            const double f = b * rate / size;
            if (f < 55.0 || f > 2000.0) continue;
            const int pc = roundToInt(69.0 + 12.0 * std::log2(f / 440.0)) % 12;
            chroma[pc] = chroma[pc].load() + data[b];
        }
    }

    int detectedKey() const   // perfiles de Krumhansl-Schmuckler
    {
        static const float prof[2][12] = {
            {6.35f,2.23f,3.48f,2.33f,4.38f,4.09f,2.52f,5.19f,2.39f,3.66f,2.29f,2.88f},
            {6.33f,2.68f,3.52f,5.38f,2.60f,3.53f,2.54f,4.75f,3.98f,2.69f,3.34f,3.17f}};
        float x[12], mx = 0;
        for (int i = 0; i < 12; ++i) { x[i] = chroma[i].load(); mx += x[i] / 12.0f; }
        if (mx < 1.0f) return -1;
        int best = -1; float bestScore = -2.0f;
        for (int k = 0; k < 24; ++k)
        {
            const float* p = prof[k / 12];
            float my = 0, xy = 0, xx = 0, yy = 0;
            for (int i = 0; i < 12; ++i) my += p[i] / 12.0f;
            for (int i = 0; i < 12; ++i)
            {
                const float a = x[(i + k) % 12] - mx, b = p[i] - my;
                xy += a * b; xx += a * a; yy += b * b;
            }
            const float score = xy / std::sqrt(xx * yy + 1.0e-9f);
            if (score > bestScore) { bestScore = score; best = k; }
        }
        return best;
    }

    void resetAnalysis() { for (auto& c : chroma) c = 0.0f; }

    void preview(const File& f)
    {
        transport.stop(); transport.setSource(nullptr); source.reset();
        if (auto* r = formats.createReaderFor(f))
        {
            source = std::make_unique<AudioFormatReaderSource>(r, true);
            transport.setSource(source.get(), 32768, &thread, r->sampleRate);
            transport.start();
        }
    }
    void stopPreview() { transport.stop(); }

    AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const String getName() const override { return "KeyFinder"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const String getProgramName(int) override { return {}; }
    void changeProgramName(int, const String&) override {}
    void getStateInformation(MemoryBlock& m) override { MemoryOutputStream(m, false).writeString(folder); }
    void setStateInformation(const void* d, int s) override { folder = MemoryInputStream(d, (size_t) s, false).readString(); }

    String folder;
private:
    static constexpr int order = 13, size = 1 << order;
    dsp::FFT fft { order };
    dsp::WindowingFunction<float> window { (size_t) size, dsp::WindowingFunction<float>::hann };
    std::array<float, size> fifo {};
    std::array<float, size * 2> data {};
    std::array<std::atomic<float>, 12> chroma;
    int pos = 0; double rate = 44100.0;
    AudioFormatManager formats;
    TimeSliceThread thread { "preview" };
    std::unique_ptr<AudioFormatReaderSource> source;
    AudioTransportSource transport;
    AudioBuffer<float> temp;
};

class Editor : public AudioProcessorEditor, private ListBoxModel, private Timer
{
public:
    explicit Editor(Proc& pr) : AudioProcessorEditor(pr), p(pr)
    {
        for (auto* c : std::initializer_list<Component*> { &title, &instrument, &keyBox, &open, &reset, &stop, &list })
            addAndMakeVisible(c);
        instrument.addItemList({"Todos","piano","guitar","bass","trumpet","perc","drum","synth","string","vocal"}, 1);
        instrument.setSelectedId(1);
        keyBox.addItem("Automatica", 1);
        for (int k = 0; k < 24; ++k) keyBox.addItem(keyName(k), k + 2);
        keyBox.setSelectedId(1);
        instrument.onChange = keyBox.onChange = [this] { filter(); };
        reset.onClick = [this] { p.resetAnalysis(); };
        stop.onClick = [this] { p.stopPreview(); };
        open.onClick = [this]
        {
            chooser = std::make_unique<FileChooser>("Carpeta de samples");
            chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories,
                [this](const FileChooser& fc)
                { if (fc.getResult().isDirectory()) { p.folder = fc.getResult().getFullPathName(); scan(); } });
        };
        list.setModel(this);
        list.addMouseListener(this, true);
        setSize(640, 440);
        scan();
        startTimerHz(2);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced(10);
        title.setBounds(r.removeFromTop(30));
        auto row = r.removeFromTop(30);
        for (auto* c : std::initializer_list<Component*> { &instrument, &keyBox, &open, &reset, &stop })
            c->setBounds(row.removeFromLeft(124).reduced(2));
        list.setBounds(r.withTrimmedTop(8));
    }
    void paint(Graphics& g) override { g.fillAll(Colour(0xff151a24)); }

private:
    void scan()
    {
        all.clear();
        if (File(p.folder).isDirectory())
            for (const auto& e : RangedDirectoryIterator(File(p.folder), true, "*.wav;*.aif;*.aiff;*.flac;*.ogg"))
                all.add(e.getFile());
        filter();
    }
    int activeKey() const { return keyBox.getSelectedId() == 1 ? detected : keyBox.getSelectedId() - 2; }
    void filter()
    {
        shown.clear();
        const int key = activeKey();
        const auto word = instrument.getSelectedId() == 1 ? String() : instrument.getText();
        const bool isDrums = word == "perc" || word == "drum";
        for (auto& f : all)
        {
            if (word.isNotEmpty() && ! f.getRelativePathFrom(File(p.folder)).containsIgnoreCase(word)) continue;
            const int k = keyFromName(f.getFileNameWithoutExtension());
            if (isDrums || key < 0 || k == key || k == relativeKey(key)) shown.add(f);
        }
        list.deselectAllRows();
        list.updateContent();
        list.repaint();
        title.setText("Tonalidad: " + keyName(key) + "   |   " + String(shown.size()) + " samples", dontSendNotification);
    }
    void timerCallback() override
    {
        const int k = p.detectedKey();
        if (k != detected) { detected = k; if (keyBox.getSelectedId() == 1) filter(); }
    }
    int getNumRows() override { return shown.size(); }
    void paintListBoxItem(int row, Graphics& g, int w, int h, bool sel) override
    {
        if (sel) g.fillAll(Colour(0xff2d5b8a));
        g.setColour(Colours::white);
        if (row < shown.size()) g.drawText(shown[row].getFileName(), 8, 0, w - 16, h, Justification::centredLeft);
    }
    void listBoxItemClicked(int row, const MouseEvent&) override { if (row < shown.size()) p.preview(shown[row]); }
    void mouseDrag(const MouseEvent& e) override
    {
        const int row = list.getSelectedRow();
        if (dragging || ! list.isParentOf(e.originalComponent) || e.getDistanceFromDragStart() < 8
            || ! isPositiveAndBelow(row, shown.size())) return;
        dragging = true;
        DragAndDropContainer::performExternalDragDropOfFiles({ shown[row].getFullPathName() }, false, this);
    }
    void mouseUp(const MouseEvent&) override { dragging = false; }
    void mouseDown(const MouseEvent&) override { dragging = false; }

    Proc& p;
    Label title;
    ComboBox instrument, keyBox;
    TextButton open { "Carpeta..." }, reset { "Reanalizar" }, stop { "Parar" };
    ListBox list;
    Array<File> all, shown;
    std::unique_ptr<FileChooser> chooser;
    int detected = -1;
    bool dragging = false;
};

AudioProcessorEditor* Proc::createEditor() { return new Editor(*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Proc(); }
