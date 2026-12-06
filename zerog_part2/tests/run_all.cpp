#include <cstdio>
#include <cstring>
#include "harness.h"

int main(int argc, char** argv) {
  const char* csv = argc > 1 ? argv[1] : "out/results.csv";
  run_features();
  run_world();
  run_orbit();
  run_input();
  run_dsp();
  run_texture();
  run_texture2();
  run_charrack();
  run_tubeaa();
  run_engine();
  run_fxchain();
  run_portmux();
  run_fxapp();
  run_hud();
  run_hudapp();
  run_space();
  run_universe();
  run_artcache();
  run_wav();
  run_resample();
  run_playq();
  run_analyzer();
  run_xmb();
  run_pluginstatus();
  run_vis();
  run_tinyheap();
  run_perfprofile();
  run_taicfg();
  run_speedstat();
  run_tidy();
  run_fastscroll();
  run_cover();
  run_pluginlist();
  run_devtest();
  run_audiochk();
  run_texgen();
  run_planets();
  run_frameadvice();
  run_bestwindow();
  run_calib();
  run_stream();
  run_layering();
  run_solo();
  run_summer_io();
  run_summer_loud();
  run_summer_third();
  run_summer_circuit();
  run_summer_eq();
  run_summer_voicing();
  run_summer_stage();
  run_summer_chain();
  run_summer_render();
  run_summer_io2();
  run_summer_rt();
  run_usbtee();
  run_taiconfig();
  run_setuplogic();
  run_report();
  run_usbbridge();

  FILE* f = std::fopen(csv, "w");
  if (!f) {
    std::perror("results.csv");
    return 2;
  }
  std::fprintf(f, "id,area,name,measured,expected,tol,unit,pass,env,version,note,spare1,spare2,spare3\n");
  int pass = 0, fail = 0, info = 0;
  const std::string env = envString();
  for (const Row& r : rows()) {
    bool isInfo = r.note == "info";
    if (isInfo) ++info;
    else if (r.pass) ++pass;
    else ++fail;
    std::fprintf(f, "%s,%s,\"%s\",%.9g,%.9g,%.9g,%s,%s,\"%s\",0.1.0,%s,,,\n", r.id.c_str(), r.area.c_str(), r.name.c_str(),
                 r.measured, r.expected, r.tol, r.unit.c_str(), isInfo ? "info" : (r.pass ? "PASS" : "FAIL"), env.c_str(),
                 r.note.c_str());
  }
  std::fclose(f);
  std::printf("checks: %d pass, %d fail, %d info   (%s)\n", pass, fail, info, env.c_str());
  for (const Row& r : rows())
    if (!r.pass)
      std::printf("FAIL %-8s %-40s measured=%.6g expected=%.6g tol=%.3g %s %s\n", r.id.c_str(), r.name.c_str(), r.measured, r.expected, r.tol, r.unit.c_str(), r.note.c_str());
  return fail ? 1 : 0;
}
