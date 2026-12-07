#pragma once

// app_internal.h - declarations of every top-level app function (phase 2).
// The ui_*.cpp / engine_dispatch.cpp files and app.cpp all see the same set;
// functions with default arguments keep the defaults HERE and drop them at the
// definition (the C++ rule: defaults live on the first declaration).

#include "app_state.h"

#ifdef _WIN32
using SockLen = int;
#else
using SockLen = socklen_t;
#endif

bool scManualRunning(int clipId);
CawScRing* sampleRingOf(int trackId);
CawScRing* scTrackRingOf(int slot);              // one ring per SuperCollider track slot (engine 2)
void updateScSlotSuppress();                     // recompute which SC track slots an FX-only VSTe consumes
void ensureSampleEngineForVstInputs();           // a VSTe input names a sample or locked source: start its sample-engine feed
void clearSampleRings();
void scRealtimeSource(void* context, float* output, unsigned long frames, int channels) noexcept;
void attachScRealtimeSource(CawAudioSettings& settings);
void pushBtnOn(ImVec4 c);
// A track that holds clips (Csound, VSTi, VSTe, SC, PD, sample). Defined HERE, in the header:
// an inline function only declared here and defined in app.cpp is invisible to the other files (GCC link error).
inline bool hasClips(const Track& t) { return t.kind == 0 || t.kind == 3 || t.kind == 4 || t.kind == 5 || t.kind == 6 || t.kind == 7; }
bool isPenTool();
int scopeDiv();
int scopeWindowMs();
std::string clipLineMessage(const std::string& l);
void logCsoundLine(const std::string& raw);
void startEngine();
void pdTransport(bool play);
void stopScEngine();
void startRender();
void cancelRender();
bool replaceOutputFile(const std::string& temporary, const std::string& final, std::string& error);
float S(float v);
void helpTip(const char* fmt, ...);
uint32_t defaultTrackRgb(int index);
ImU32 trackColor(int i, int alpha = 255, uint32_t custom = 0);
float automationHeight(const Track& track, const std::string& channel);
TrackFolder* findFolder(int id);
bool trackHiddenByFolder(const Track& t);
void pruneFolders();
int folderMemberCount(int id);
void setTrackFolder(int idx, int folderId);
int newFolderFor(int idx);
bool autoShown(const Track& track, const std::string& channel);
bool trackHasMidi(const Track& track);
bool midiShown(const Track& track);
float automationHeightSum(const Track& track);
float automationLaneTop(const Track& track, float baseY, const std::string& channel);
float midiLaneTop(const Track& track, float baseY);
uint32_t automationColor(const Track& track, const std::string& channel, int laneIndex);
void fixName(std::string& n);
void ensureUniqueInstrumentName(int trackIndex);
double clampTimelineTime(double t);
uint32_t storedRgb(uint32_t rgb);
uint32_t clipColorValue(const Track& lane, const Clip& clip);
std::string clipDescription(const Clip& c);
bool isReservedInstrName(const std::string& n);
bool clipNameUsed(const std::string& n, const Clip* except);
bool clipNameConflict(const std::string& n, const Clip* self);
void renameClipGroup(const Clip& clip, const std::string& oldName);
void ensureUniqueClipName(Clip& clip);
void syncSharedCode(const Clip& src);
std::string nextClipName(const std::string& laneName);
Clip makeClip(const Track& lane, double start, double dur, const std::string& code);
Clip* findClip(int clipId, int* laneIndex = nullptr);
MidiClip* findMidiClip(int id, int* laneIndex = nullptr);
int newMidiId();
void removeMidiClipsOf(int clipId);
void openMidiEditorFor(int laneIndex, const Clip& clip);
void ensureMidiClipFor(int laneIndex, const Clip& clip);
Clip* selectedClip(int* laneIndex = nullptr);
void duplicateClipAsNew(int laneIndex, int clipIndex);
void duplicateSelectedClips();
void deleteSelectedMidiClips();
void logLine(const std::string& s);
std::string chooseAudioPath();
cawaudio::AudioHandle audioClipData(const Clip& c, std::string& error);
void audioKillClipVoices(int clipId);
void closeSampleOutput();
void ensureSampleOutput();
void handAudioCardToNextStream();
std::array<int, 8> audioClipOutMap(const Clip& c, const cawaudio::AudioHandle& data);
void deleteSelectedClips();
void setPrimaryFromSet();
int addTrack(const std::string& name, const std::string& templateCode);
int addLangTrack(int /*lang*/);
int addNonCsoundTrack(bool superCollider);
int addFreeAutomationTrack();
int addMarkerTrack();
int addVstTrack(bool instrument);
int addAudioTrack();
void logScriptError(const char* what, int clipId, const std::string& clipName, const vstscript::Program& prog);
std::shared_ptr<const vstscript::Program> sampleScript(const Clip& c);
bool initAudioClip(Clip& c, const std::string& presetPath = std::string());
void upgradeVsteDefaultClips();
void addClip(int laneIndex, double start, double dur, const std::string& code, const std::string& name = std::string());
void normalizeClips();
void clearAutoSelection();
Track* findTrackById(int id, int* index = nullptr);
std::vector<AutoPoint>* selectedAutoLane();
void validateAutoSelection();
void insertAutoPointSorted(std::vector<AutoPoint>& points, const AutoPoint& point);
void sortLaneKeepSelection(std::vector<AutoPoint>& points, std::set<int>& selection);
PdUiControls pdControls(const Clip& clip);
ParsedTrack pdParsedForUi(const Track& track,const Clip* only=nullptr);
void laneValueRange(const Track& track, const std::string& channel, double& lo, double& hi, double& initial);
double laneQuantizeValue(const Track& track, const std::string& channel, double value);
const CawParam* laneParameter(const ParsedTrack& parsed, const std::string& channel);
void ensureAutoLane(Track& t, const std::string& channel);
void replaceDotsInRange(std::vector<AutoPoint>& lane, double t0, double t1, const std::vector<AutoPoint>& fresh);
void selectDotsInRange(const Track& t, const std::string& channel, double t0, double t1);
void thinSamples(std::vector<AutoPoint>& s, double eps);
void thinToLimit(std::vector<AutoPoint>& s, double eps, size_t maxPoints);
double waveUnit(int shape, double ph);
std::vector<AutoPoint> genWavePoints(int shape, double rate, double amp, double centerValue, double lo, double hi, double t0, double t1);
bool autoSelBounds(const std::vector<AutoPoint>& lane, const std::set<int>& sel, double& tMin, double& tMax, double& vMin, double& vMax);
void reshapeDots(std::vector<AutoPoint>& lane, const std::vector<int>& idx, const std::vector<AutoPoint>& orig, double dStart, double dEnd, double stretch, double morph, double lo, double hi, double anchorT = -1.0, double anchorSpan = -1.0);
WaveHandles waveHandlePos(float x0, float x1, float yTop, float yBot, float yMid, float ly0, float ly1, float xMax);
void drawWaveHandles(ImDrawList* dl, const WaveHandles& h, int active);
void recFeed(int idx, float v);
bool hasAutoSelection();
std::map<std::pair<int, std::string>, std::set<int>> allSelectedDots();
void setAllSelectedDots(const std::map<std::pair<int, std::string>, std::set<int>>& all, int primaryTrack, const std::string& primaryChannel);
void deleteSelectedAutoPoints();
void endChildTight();
int strCb(ImGuiInputTextCallbackData* d);
bool inputStr(const char* label, std::string& s, ImGuiInputTextFlags flags, ImGuiInputTextCallback chain = nullptr);
bool inputStrHint(const char* label, const char* hint, std::string& s);
bool inputMulti(const char* label, std::string& s, ImVec2 size, ImGuiInputTextFlags flags);
int nameFilter(ImGuiInputTextCallbackData* d);
LogLine classifyLog(const std::string& text);
void pushLog(LogLine&& l);
std::string timeText(double t);
const Clip* clipByName(const std::string& name);
void fillLoc(LogLine& l, const std::string& clipName, int line, const std::string& markText);
void logClipError(const char* language, const Clip& clip, const std::string& message);
void logClipErrorById(const char* language, int clipId, const std::string& message);
void setScErrorLocation(int line, bool approximate, const std::string& clue);
void startScError(int clipId, const std::string& message);
void updateScErrorHeadline(const std::string& line);
pd_patch_editor::Buffer* pdEditorBuffer(const Clip& clip);
pd_diagnostics::SourceLine inferPdEditorLocation(const Clip& clip, const std::string& message);
void logPdClipMessage(int clipId, const std::string& message);
void logPdNote(const std::string& note);
void logPdFailureStatus(const std::string& status);
void diagClearAll();
void diagClearClip(const std::string& name);
void drainPdControlOutputs();
bool writeTextFile(const std::string& path, const std::string& text);
std::string chooseProjectPath(bool saveAs);
std::string chooseIncludePath();
void saveProject(bool saveAs);
void stopPlayback();
void closeScSoloOutput();
void restoreScSoloOutput();
void ensureVstSoloOutput();
void stopVstEngine(bool unloadPlugins = false);
void startVstEngine();
void vstEngineCheckJobs(float dt);
bool engineIsUp();
std::map<int, unsigned> collectVstInputMasks(const Project& project);
std::set<int> collectVstActiveTracks(const Project& project);
void playNotice(const std::string& text, const std::string& shortText);
void splitCaw(const std::string& code, std::string& patch, std::string& caw);
std::string csoundExePath();
void refreshAudioDevices(bool includeCsound = true);
void validateAudioDeviceSelection();
void historyReset();
void adoptProject(Project&& project, const std::string& path);
void openProjectPath(const std::string& path);
void newProject();
void openProject();
bool nameHasTag(const std::string& name, const std::string& tag);
std::string windowsDefaultEndpointName(bool capture);
int pickDefaultDevice(const std::vector<AudioDevice>& list, const std::string& tag, bool capture);
void refreshAudioDevices(bool includeCsound);
CawAudioSettings pdAudioSettings();
bool scHasSharedAudioOwner();
bool startScSoloOutput(std::string& error);
bool startPdPatch(const std::string& patch, int clipId, std::string& error);
void stopPdPatch();
std::filesystem::path pdConfigPath();
void savePdLibraryPath();
std::filesystem::path scConfigPath();
void saveScLangPath();
std::filesystem::path scSynthConfigPath();
void saveScSynthPath();
std::string scLangExePath();
bool scNrtAvailable();   // sclang + scsynth.exe found: the offline SuperCollider render can run (sc_nrt.h)
std::string writePrivateSclangConf();
std::string scSynthLibraryPath();
std::string scBootstrap(int outputChannels, int serverPort);
void shareEngineDlls();
bool startScEngine();
int newScInstanceId();
int scTrackSlot(int trackId);
bool sendScClip(const Clip& clip, double delay, double duration, double p4, double p5, int trackSlot, const std::string& codeOverride = std::string());
void stopScClip(int clipId);
void stopAllScClips();
bool scClipRunning(int clipId);
void launchScClip(const Clip& clip, double durOverride = 0.0);
unsigned long long scTimelineSignature(const Project& project);
void pollScAutomation();
void drawMasterFxWindow();
void scTimelineWindows(double from);
void scheduleScTimeline(double from, bool restart = false);
void pollScEngine(float /*dt*/);
void pollCawHub();
void ensureCawAudioInput();   // open the soundcard input (mic) when the project needs it
std::vector<std::string> collectCawHubNames();
void collectCawBusNames(std::vector<std::string>& sends, std::vector<std::string>& recvs);   // cawbsend / cawbrecv names in the Csound code
bool testPdLibrary(std::string& error);
bool historyBusy();
void historyCommit(std::string now);
void historyTick(float dt);
void historyFlush();
void restoreSnapshot(const std::string& data);
bool canUndo();
bool canRedo();
void undo();
void redo();
void toggleHideAllAutomation();
void showAllAutomation();
void toggleHideAllMidi();
void showAllMidi();
void runJoinTool();
const char* renderExtension(int format);
std::filesystem::path renderFilePath();
std::string scoreAudioPath();
bool refreshScoreSpectrum(bool force);
void generateScore(bool detailed, bool blackWhite);
void exportCodeClips(code_export::Mode mode, code_export::Filter filter);
void drawLaneName(const char* id, std::string& name, const std::string& fallback);
float fitWidth(const char* sample, float minW = 0.f);
bool comboFit(float minW, const char* id, int* cur, const char* items);
bool comboFit(float minW, const char* id, int* cur, const char* const items[], int count);
void drawTrackScoreMenu(Track& t);
void drawMidiScoreMenu(Track& t);
void drawAutoStrokeControls(Track& t, const std::string& channel, int shape);
void drawAutoScoreMenu(Track& t, const std::string& channel);
void drawClipScoreMenu(Clip& c, Track* lane = nullptr);
void drawScoreMarkList(const char* idPrefix, std::vector<ScoreMark>& list, bool section);
void drawScoreRoutingMap();
void drawScoreMapWindow();
void drawScoreExportControls();
void drawScoreExportWindow();
void drawCodeExportWindow();
void drawLogo(ImDrawList* dl, ImVec2 origin, float size);
int multiCb(ImGuiInputTextCallbackData* d);
bool inputMulti(const char* label, std::string& s, ImVec2 size);
void drawScoreEditor();
void drawMainMenuBar();
bool looksLikeFilePath(const std::string& t);
std::string findInstalledExe(const char* folderPrefix, const std::vector<std::string>& relPaths, const char* exeName);
std::string resolveProgram(const std::string& typed, const char* bareName, const char* folderPrefix, const std::vector<std::string>& relPaths, const char* exeName);
bool ensureCsoundMathProbe(bool force = false);
double engineOutputLatency();
void closeMonitorSocket();
bool openMonitorSocket();
void updateSpectrumDerived();
void analyzeCurrentRaw();
void applyRawSamples(const float* left, const float* right);
void applyMonitor(char tag, int start, const std::vector<float>& values);
bool handleMonitorLine(const std::string& l);
void pollMonitor();
void noteRealtimeOpcodeError(const std::string& line);
void drainPlayOutput();
void updateRecording();
void seedScLaneDefaults();   // push every SC lane's default into the language after boot
bool trackHasRec(const Track& t);
void drawWavePopup(Track& lane, Clip& clip);
void updateMeters(float dt);
int scTrackMeterChannels(const Track& t);   // the SC meter follows the clip code's channel count
void writeSerial();
void sendCommand(bool replace, const std::string& rows, int count);
void resetCommands();
int numberOf(const std::vector<std::string>& v, const std::string& name);
void warnAddedAfterRun();
std::vector<VstJob> collectVstJobs(const Project& project, const std::vector<LaneMeterInfo>& meters, bool ignoreMuteSolo = false);
std::vector<VstJob> collectVstEngineJobs();
std::vector<std::string> collectVstTapChannels(const std::vector<VstJob>& jobs);
void pushVstTapsToCsound();
std::vector<VstSoloNote> buildVstSoloNotes();
std::vector<VstScript> buildVstScripts();
std::vector<VstScript> buildVstScripts(const Project& proj);
bool trackIsVst(int trackId);
std::set<int> vstSoloActiveIds();
std::vector<std::pair<std::string, double>> vstGateValues();
void pushVstActiveLive();
bool anyVstiTrack();
bool anyVsteTrack();
bool anyVstTrack();
void wireVstUiHooks();
void vstEngineJoinTransport();
bool applyVstInstrumentJobs(const std::vector<VstJob>& jobs);
void vstEngineAfterLoad();
bool vstEngineLoadJobs(const std::vector<VstJob>& jobs);
void stopVstEngine(bool unloadPlugins);
void vstEngineTick(float dt);
std::string num(double v);
std::string row(int type, int ix, double delay, double dur, double a, double b);
void commandStopAll();
void commandPlayFrom(double t, bool stopFirst);
void commandStartClip(const Clip& clip, double dur, double p4, double p5);
void commandStopClip(const Clip& clip);
void cleanupRenderTemps();
void startRenderNow();
void drawExportOptions(CsoundSettings& s);
void drawAudioExport();
bool startFallbackEncoder();
void tickAutosave(float dt);
double audioSegsTotal(const Clip& c);
unsigned long long audioClipSignature(const Clip& c, float trackVolume = 1.f);
cawaudio::VoiceSpec audioClipVoiceSpec(const Clip& c, int trackId, double from, float trackVolume = 1.f);
void masterChainRender(float* buffer, unsigned long frames, int channels) noexcept;
float trackVolumeOf(int trackId);
void applySampleClip(Clip& c, int trackId);
float trackVolumeAutomation(const Track& t, double time);
void scheduleAudioTimeline(double from, bool restart);
bool audioTracksExist();
void audioClockSync(double playhead);
void audioTrimLeft(Clip& c, double delta);
void audioCapRight(Clip& c);
void cutAudioClipAt(int trackIndex, int clipIndex, double t);
bool audioClipsSelected();
void joinAudioSelectedClips();
void mixedPdTransport(bool playing);
void tickTimeline(float dt);
void pushEngineTrackGains(double time, bool force = false);   // the fader x volume lane -> live Csound / PD / SuperCollider
void playNotice(const std::string& text, const std::string& shortText = std::string());
bool makePdPlan(std::vector<pd_timeline::Event>& events, std::string& error, bool includeMuted = false);
void refreshMixedPdPlan(float dt);
void refreshPdPlan(float dt);
void tickPdTimeline(float dt = 0.f);
void addExtraOpcode(const std::string& name);
void scanUserOpcodes(const std::string& code);
void runClipNow(const Clip& clip);
bool pushClipCodeToEngine(const Clip& clip);
void runClip(const Clip& clip);
bool clipRunning(const Clip& clip);
void stopClipRun(const Clip& clip);
void restartClipForLiveCode(const Clip& clip, const Track& track);
void applyLiveClipCode(const Clip& clip, const Track& track);
void applyScClip(const Clip& clip);
bool applyClipCodeNow(const Clip& clip, const Track& lane);
void markLiveCodeEdit(const Clip& clip);
bool resolveOrcLine(const std::string& l, std::string& text, std::string& name, int& src);
void pollTestAndScan(float dt);
void pollProcesses(float dt);
void cutMidiClipAt(int laneIndex, int midiIndex, double t);
void joinSelectedClips();
bool timelinePlaying();
void toggleTimelinePlay();
void sampleRecordTick();
void engineMidiRefresh();
// controller_runtime.cpp: controller tracks (kind 8), MIDI devices, the virtual controller
void controllerTick();
int addControllerTrack();
double controllerLaneValue(const Track& t, const std::string& lane);
int importMidiFile(const std::string& path, double at);
bool exportControllerTrack(const Track& t, const std::string& path);
void controllerLaneMenu(Track& t);
void drawControllerLane(const Track& t, ImDrawList* dl, float x0, float x1, float y0, float y1, double scrollX, double pps, uint32_t rgb);
std::vector<std::string> controllerParamLanes(const Track& t);   // the CC / bend / aftertouch lanes of a controller track, in order
int controllerParamNo(const Track& t, const std::string& lane);   // 1-based slot of a CC lane for a VST target set to Parameters (P1..P8); 0 = none. An engine target reads the lane by its own name instead (cawr).
std::string controllerHubLaneName(const std::string& trackName, const std::string& lane);   // the hub channel an engine target reads a controller lane from: "<lane>_<ControllerTrackName>"
void drawControllerSendWindows();   // the SND window of every controller track (where its notes and CC lanes go)
void drawVirtualController();
void openVirtualController();
void toggleVirtualController();
void drawMidiSettings();
void drawKeyEditor();
void drawScoreLive();
void drawConsoleExport();
void consoleCopy(bool allShown);
void loadMidiSettings();
void saveMidiSettings();   // engine_dispatch.cpp: the VST tracks' "midi =" routing -> engine_midi.h
void openSampleCodec(int clipId);   // ui_sample_codec.cpp: the decode / encode window of a sample clip
void drawSampleCodecs();   // ui_timeline.cpp: ends a sample-track take when the transport stops
void seekTimeline(double t);
// TRACK FREEZE (Cubase-style lock): state in track_freeze.h, definitions in engine_dispatch.cpp.
bool freezeTrackBegin(int trackIdx);   // starts the render pass (the lock button); false + console message when impossible
void freezeUnfreeze(int trackIdx);     // unlock: delete the WAV, the live engines play again
void freezeTick();                     // every UI frame: watches the render pass (finalize / cancel)
void freezeCancel();                   // abort the pass from the progress dialog
bool freezeActive();
bool freezeOffline();
float freezeProgress();
const std::string& freezeTrackName();
const std::string& freezeError();
// A VSTe lock renders its current sources through the plugins directly, then locks only the rack.
std::vector<int> freezeVsteSources(int rackIdx);           // the tracks the enabled inputs name
bool freezeVsteReady(int rackIdx, std::string& problem);   // can the direct rack render run right now?
bool freezeVsteBegin(int rackIdx);
bool freezeVsteRenderAll(int rackIdx);                     // queue the source freezes, then the rack bounce (offline)
std::string cawExportDir(const char* kind);                // where CAW saves generated files: <user>/caw/exports/<kind> or <project>/exports/<kind> (Settings > Files)
int unmuteAllTracks();
int unsoloAllTracks();
void drawTransport();
bool primsConvex(const std::vector<ImVec2>& v);
void drawShapePrims(ImDrawList* dl, int shape, float x0, float y0, float x1, float y1, ImU32 line, ImU32 fillSoft, double ratio = 1.0);
ImU32 codeTokColor(int kind);
void drawMarkItem(ImDrawList* dl, int trackIdx, const Track& track, const TrackMark& mk, float x0, float x1, float top, float bot, uint32_t rgb);
void drawLedMeter(ImDrawList* dl, float x0, float x1, float top, float bottom, float db, bool clip, bool gray = false, bool master = false);
void qSelectedClips();
void drawClipQMenu();
void drawChevron(ImDrawList* dl, float x, float y, float radius, bool right, ImU32 color);
void drawArrange(float belowH, float rightW);
float catmullRom(float p0, float p1, float p2, float p3, float t);
void gotoClipLine(int clipId, int line);
void drawConsolePanel(ImDrawList* dl, const PRect& r, ImU32 panel, ImU32 frame, ImU32 label);
void drawMeterPanel(float dt, float width, float belowH);
void drawMonitorSplitter();
void drawMonitor(float dt);
bool intCombo(const char* label, int& v, std::initializer_list<int> opts);
bool devCombo(const char* label, int& idx, const std::vector<AudioDevice>& list, const std::string& tag = std::string());
std::string engineSettingsToText(const CsoundSettings& s);
bool parseEngineLine(const std::string& raw, std::string& key, double& value);
bool isOptionLine(const std::string& raw);
void applyEngineText(CsoundSettings& s, const std::string& text);
std::string engineTextProblems(const std::string& text);
void drawSettings();
const TextEditor::LanguageDefinition& csoundLanguage();
void winMaxPrepare(int key);
void winMaxTitleButton(int key);
void winMaxPrepareT(const char* title);   // the same maximize box, keyed by the window title
void winMaxTitleButtonT(const char* title);
bool codeEditorBody(std::unordered_map<int, std::unique_ptr<TextEditor>>& editors, int key, std::string& code, float reserveBottom = 0.f, int lang = 0, bool diag = false);
bool colorPicker(const char* id, uint32_t& color, uint32_t fallback);
std::vector<UdoPoolEntry> projectUdoEntries();
void poolSplitter(const char* id, float& width);
std::string audioVariableName(const Clip& clip, const AudioAsset& asset);
void insertAudioIntoClip(Clip& clip, const AudioAsset& asset);
void drawUdoPool();
std::string poolInstrName(const std::string& code);
void drawInstrPool();
void drawAudioPool();
void drawOrchestraPool();
void drawIncludePool();
void midiToggleButton(int laneIndex, Clip& clip, const char* idSuffix);
void drawX3FieldsPopup(Clip& clip, bool pd);
void drawEditor();
const char* midiPitchName(int pitch);
bool midiZoomSlider(const char* id, float& zoom);
// Whole-number dB text box (master / track volume): one click does nothing, a double-click selects the whole
// number ready to type, Enter or a click elsewhere applies it, Esc cancels. No drag, no partial selection.
bool dbIntBox(const char* id, int& db, int minDb, int maxDb, float width, const char* suffix);
void midiPitchSlider(const char* id, int& pitchLow);
void drawMultiMidiEditor();
void drawMidiEditor();
void drawTakeEditor();      // piano roll + CC lane editor of a controller take
int takeCreate(Track& t, double start, double dur);   // a new empty take on a controller track (returns its index)
void openSoundEditor(int clipId, int view);   // the sound editor window of a sample clip (view 0 waveshape, 1 spectrogram)
void drawSoundEditors();
bool soundEditorFocused(); // a sound editor window has the keyboard focus: the project undo/redo (Ctrl+Z / Ctrl+Y) stays out of its way
void appOpenProjectPath(const char* path);
void appQueueFileDrop(const char* path, int x, int y);
bool appTakeQueuedFileDrop(std::string& path, int& x, int& y);
void appSetupStyle(float dpi);
void appSetCodeFonts(ImFont* regular, ImFont* bold, ImFont* italic);
void appSetMarkFonts(ImFont* ui, ImFont* code);
void appPrepareLogo();
bool appNeedsResponsiveFrames();
bool appEnginesIdleRunning();
void appDrawStartupSplash();
bool isSystemSuperColliderPath(const std::string& path);
void appInit();
float helpPanelHeight();
void drawHelpPanel();
void appFrame(float dt, bool visible);
void appRequestClose();
bool appQuitRequested();
