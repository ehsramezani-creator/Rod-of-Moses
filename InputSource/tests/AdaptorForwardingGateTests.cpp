#include "AdaptorForwardingGate.h"
#include <cstdint>
#include <cstdlib>
#include <iostream>
namespace {
void check(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAILED: " << message << '\n'; std::exit(EXIT_FAILURE); }
}
}
int main() {
    inputsource::AdaptorForwardingGate gate;
    std::uint64_t sequence = 99;
    check(!gate.isActive(), "forwarding starts inactive");
    check(!gate.nextSequence(sequence), "inactive gate rejects sequence allocation");
    check(gate.sequence() == 0, "inactive allocation does not advance sequence");
    check(gate.activate(), "gate activates once");
    check(!gate.activate(), "repeated activation is rejected");
    check(gate.nextSequence(sequence) && sequence == 1, "first forwarded frame is sequence 1");
    check(gate.deactivate(), "gate can be temporarily deactivated");
    check(!gate.deactivate(), "repeated deactivation is rejected");
    check(!gate.nextSequence(sequence), "paused gate rejects new forwarding");
    check(gate.sequence() == 1, "pause preserves the previous sequence");
    check(gate.activate(), "gate resumes");
    check(gate.nextSequence(sequence) && sequence == 2, "resumed forwarding continues the same sequence");
    gate.resetSequence();
    check(gate.isActive(), "sequence reset does not change activation state");
    check(gate.nextSequence(sequence) && sequence == 1, "reset starts the active stream at sequence 1");
    gate.stop();
    check(!gate.isActive(), "full stop deactivates forwarding");
    check(gate.sequence() == 0, "full stop resets sequence");
    check(!gate.nextSequence(sequence), "stopped gate rejects forwarding");
    std::cout << "All AdaptorForwardingGate tests passed.\n";
    return EXIT_SUCCESS;
}
