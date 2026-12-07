#pragma once
// The remake's yes/no question (Modern, #133: "build a connection to the outside?"). The original has no such window;
// it is built in the style of its dialogs: grey body, the text lines centred, the buttons YES and NO. A caller states
// the question and opens the registered window:
//
//     request_question({.lines = {...}, .on_answer = [&](bool yes) {...}});
//     ctx.open_window("question");
//
// The window is modal; a button (or the keys J / Y and N) calls `on_answer` and closes. Esc or a right click closes it
// without an answer (the caller treats that as "no"). Texts are in the game's encoding.
#include <functional>
#include <string>
#include <vector>

namespace oa4::app {

struct QuestionRequest {
    std::vector<std::string> lines{};  // one to three lines of at most 36 characters
    std::function<void(bool yes)> on_answer{};
};

// The request the next opening of "question" consumes (the registry opens windows by name only).
void request_question(QuestionRequest request);

inline constexpr int kQuestionWindowId = 2133;  // background id (the remake's windows use 2000..)

}  // namespace oa4::app
