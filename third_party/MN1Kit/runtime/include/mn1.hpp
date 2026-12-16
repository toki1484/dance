#pragma once
#include <string_view>
#include <stdexcept>

namespace hi::mn1 {
// Standard stand, measured from vertical. The LCD frame and miniature
// use opposite rotations of this magnitude relative to the desktop.
inline constexpr float standDegrees=25.f;
// Unknown means no reliable identity. Generic is a Sony SR display without a
// model number. Other includes contradictory or unsupported ELF identities.
enum class Model { Unknown, Generic, MN1, SR1, SR2, Other };
Model classify(std::string_view name);
const char* label(Model model);
struct Inventory {
    int mini=0, others=0, sr1=0, sr2=0;
};

struct WrongTarget : std::runtime_error {
    Model detected;
    explicit WrongTarget(Model model,const char* reason)
        :std::runtime_error(reason),detected(model){}
};
}
