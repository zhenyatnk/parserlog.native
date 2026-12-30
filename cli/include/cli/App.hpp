#pragma once

#include <cli/Clipboard.hpp>
#include <cli/Common.hpp>
#include <cli/ContextBuilder.hpp>
#include <cli/GroupMarks.hpp>
#include <cli/LogDocument.hpp>
#include <cli/Navigator.hpp>
#include <cli/ScreenComposer.hpp>
#include <cli/SearchController.hpp>
#include <cli/SearchHistory.hpp>
#include <cli/SearchHistoryStore.hpp>
#include <cli/Terminal.hpp>
#include <cli/ThreadIndex.hpp>

#include <string>

namespace parserlog {
namespace native {
namespace cli {

enum class AppState
{
    Normal,
    Input
};

class App
{
public:
    // historyStore keeps the search history between runs: it is read when the
    // App is created and written after every successfully applied pattern.
    // Without a store (--no-history, the unit tests) the history lives in
    // memory only.
    App(LogDocument &document, Terminal &terminal, Clipboard &clipboard,
        SearchHistoryStore *historyStore = nullptr);

    void run();
    void render();
    void handleKey(const KeyEvent &event);

    AppState state() const { return m_State; }
    ContextMode contextMode() const { return m_ContextMode; }
    bool running() const { return m_Running; }
    const std::string &inputBuffer() const { return m_InputBuffer; }
    const std::string &statusMessage() const { return m_StatusMessage; }
    bool statusIsError() const { return m_StatusIsError; }
    int textScrollOffset() const { return m_TextScrollOffset; }
    const ScreenFrame &lastFrame() const { return m_LastFrame; }

    SearchController &search() { return m_Search; }
    Navigator &navigator() { return m_Navigator; }
    GroupMarks &marks() { return m_Marks; }
    ContextBuilder &contextBuilder() { return m_Context; }
    ThreadIndex &threadIndex() { return m_ThreadIndex; }
    ScreenComposer &composer() { return m_Composer; }
    const SearchHistory &history() const { return m_History; }

private:
    void handleNormalKey(const KeyEvent &event);
    void handleInputKey(const KeyEvent &event);
    void applyInput();
    void resetSearch();
    void scrollTextHorizontally(int delta);
    void toggleContextMode();
    void copyCurrentContext();
    void toggleMark();
    void copyMarkedGroups();
    void setStatus(const std::string &message, bool isError);
    void copyToClipboard(const std::string &text, const std::string &successMessage);

    LogDocument &m_Document;
    Terminal &m_Terminal;
    Clipboard &m_Clipboard;
    SearchHistoryStore *m_HistoryStore = nullptr;
    ThreadIndex m_ThreadIndex;
    ContextBuilder m_Context;
    GroupMarks m_Marks;
    SearchController m_Search;
    Navigator m_Navigator;
    ScreenComposer m_Composer;
    SearchHistory m_History;

    AppState m_State = AppState::Normal;
    ContextMode m_ContextMode = ContextMode::AllThreads;
    bool m_Running = true;
    std::string m_InputBuffer;
    int m_TextScrollOffset = 0;
    std::string m_StatusMessage;
    bool m_StatusIsError = false;
    ScreenFrame m_LastFrame;
};

} // namespace cli
} // namespace native
} // namespace parserlog
