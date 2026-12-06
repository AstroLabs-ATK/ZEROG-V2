// Prints the layout and a scripted flight from include/zerog/universe.h so demo/parity.js can compare the JS port.
#include <cstdio>
#include <string>
#include "zerog/universe.h"
using namespace zerog::universe;
int main() {
  std::vector<AppKey> k; for (int i = 0; i < 90; ++i) { AppKey a; a.seed = zerog::space::hashStr(("APP" + std::to_string(i)).c_str()); a.letter = char('A' + (i * 26) / 90); a.recent = i < 5; k.push_back(a); }
  Universe u; u.build(k.data(), 90);
  for (auto& p : u.planets()) std::printf("P %.9f %.9f %.9f %.9f %d\n", p.pos.x, p.pos.y, p.pos.z, p.radius, p.galaxy);
  Flight f; f.init(&u); FlightInput in; in.z = 1; in.sx = 0.4f;
  for (int i = 0; i < 300; ++i) { if (i == 150) { in = FlightInput(); in.warp = true; in.warpTarget = u.warpTargets().back().planet; } else if (i > 150) in = FlightInput(); f.step(1.0 / 60, in); if (i % 50 == 49) std::printf("F %.9f %.9f %.9f %.9f %.9f\n", f.pos().x, f.pos().y, f.pos().z, f.logScale(), double(f.roll())); in.warp = false; }
  std::vector<DrawPlanet> it; std::vector<zerog::space::Star> st; f.project(960, 544, it, st); std::printf("D %zu %zu\n", it.size(), st.size());
  if (!it.empty()) std::printf("D0 %.4f %.4f %.4f %d\n", it[0].sx, it[0].sy, it[0].sr, it[0].index);
}
