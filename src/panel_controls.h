#pragma once
#include <array>
#include <string_view>
namespace d20 {
struct PanelBinding { std::string_view id; unsigned row,column; };
// Service Notes p.20: SWS0..4 × SWD0..7. Enable only verified, supported pages.
inline constexpr std::array<PanelBinding,39> panelBindings{{
    {"exit",0,0},{"edit",0,1},{"tuneFunction",0,2},{"midi",0,3},{"compare",0,4},{"write",0,5},{"dataTransfer",0,6},{"enter",0,7},
    {"bank1",1,0},{"bank2",1,1},{"bank3",1,2},{"bank4",1,3},
    {"bank5",1,4},{"bank6",1,5},{"bank7",1,6},{"bank8",1,7},
    {"number1",2,0},{"number2",2,1},{"number3",2,2},{"number4",2,3},
    {"number5",2,4},{"number6",2,5},{"number7",2,6},{"number8",2,7},
    {"ab",3,0},{"internalCard",3,1},{"synth",3,2},{"rhythm",3,3},{"sequencer",3,4},{"mode",3,5},{"displayDown",3,6},{"displayUp",3,7},
    {"stop",4,1},{"start",4,2},{"tempo",4,3},{"valueDown",4,4},{"valueUp",4,5},{"cursorLeft",4,6},{"cursorRight",4,7}
}};
inline const PanelBinding* panelBinding(std::string_view id) {
    for(const auto& binding:panelBindings)if(binding.id==id)return &binding;
    return nullptr;
}
inline bool wiredPanelPosition(unsigned row,unsigned column) {
    for(const auto& binding:panelBindings)if(binding.row==row&&binding.column==column)return true;
    return false;
}
}
