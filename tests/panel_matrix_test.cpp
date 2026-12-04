#include "panel_matrix.h"
#include <iostream>
#include <stdexcept>
void check(bool c,const char* why) { if(!c) throw std::runtime_error(why); }
int main() {
 try {
    d20::PanelMatrix p;
    check(p.read(0)==255 && p.read(255)==255,"released matrix");
    for(unsigned row=0;row<5;++row) for(unsigned col=0;col<8;++col) {
        p.set(row,col,true);
        check(p.read(uint8_t(~(1<<row)))==uint8_t(~(1<<col)),"selected switch polarity");
        check(p.read(255)==255,"unselected row leaked");
        p.set(row,col,false);check(p.read(0)==255,"release did not clear switch");
    }
    p.set(3,5,true);check(p.read(0xF7)==0xDF && p.read(0xEF)==255,"SW13 Multi/Perf mapping");
    p.set(1,2,true);check(p.read(0)==0xDB,"simultaneous row combination");
    p.set(5,0,true);p.set(0,8,true);check(p.read(0)==0xDB,"invalid coordinates modified matrix");
    p.releaseAll();check(p.read(0)==255,"release-all failed");
    d20::PanelMatrix second;p.set(3,5,true);check(second.read(0)==255,"instance isolation");
    std::cout << "PASS: panel all 40 positions, selection, polarity, release, multiple keys and isolation.\n";
 } catch(const std::exception& e) { std::cerr << "FAIL: " << e.what() << '\n'; return 1; }
}
