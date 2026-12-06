// Tests for include/zerog/tidy.h (Storage Tidy rules)
#include <set>
#include <string>
#include <vector>
#include "harness.h"
#include "zerog/tidy.h"
using namespace zerog::tidy;

static const Item* findItem(const std::vector<Item>& v, const char* path) { for (const Item& i : v) if (i.path == path) return &i; return nullptr; }

void run_tidy() {
  TRUE_("TD1", "tidy", "title id pattern: 4 capitals + 5 digits; homebrew-style ids are not matched",
        isTitleId("PCSE00120") && isTitleId("NPXS10015") && !isTitleId("VITASHELL") && !isTitleId("ZEROGSPD1") && !isTitleId("pcse00120") && !isTitleId("PCSE0012"));
  TRUE_("TD2", "tidy", "protected places: apps, patches, saves, licences, plugins, other devices, the trash itself",
        isProtected("ux0:app/PCSE00120") && isProtected("UX0:App") && isProtected("ux0:user/00/savedata") && isProtected("ur0:tai/x.suprx") &&
        isProtected("vs0:sys") && isProtected("ux0:zerog_trash/1/ux0/data") && isProtected("ux0:pspemu/PSP/GAME") && !isProtected("ux0:data/PCSE00120") &&
        !isProtected("ux0:application_backup.vpk"));
  {
    const std::vector<Entry> files = {
        {"ux0:data/PCSE00120", 5000, true, false},   // installed elsewhere -> never listed
        {"ux0:data/PCSB00999", 7000, true, false},   // not found -> offered, not preselected
        {"ux0:data/VITASHELL", 100, true, false},    // homebrew name -> never listed
        {"ux0:data/emptyone", 0, true, true},
        {"ux0:downloads/game.vpk", 50000, false, false},
        {"ux0:VitaShell.VPK", 9000, false, false},
        {"ux0:data/somewhere/thing.vpk", 9000, false, false},   // a .vpk inside an app's data folder is not offered
        {"ux0:temp/x.tmp", 10, false, false},
        {"ux0:app/PCSE00120/eboot.bin", 900ull * 1024 * 1024, false, false},   // protected even though large
        {"ux0:video/big.mp4", 300ull * 1024 * 1024, false, false},            // protected media
        {"ux0:data/emu/rom.iso", 200ull * 1024 * 1024, false, false},
    };
    const auto v = classify(files, {"PCSE00120"});
    const Item* orphan = findItem(v, "ux0:data/PCSB00999"); const Item* inst = findItem(v, "ux0:downloads/game.vpk"); const Item* root = findItem(v, "ux0:VitaShell.VPK");
    TRUE_("TD3", "tidy", "orphan data is offered but never preselected; installed and homebrew-named folders are never listed",
          orphan && orphan->offered && !orphan->preselect && !findItem(v, "ux0:data/PCSE00120") && !findItem(v, "ux0:data/VITASHELL"));
    TRUE_("TD4", "tidy", "installers in downloads and the ux0 root, and temp files, are offered and preselected; a .vpk inside a data folder is not",
          inst && inst->preselect && root && root->what == Installer && findItem(v, "ux0:temp/x.tmp") && !findItem(v, "ux0:data/somewhere/thing.vpk") &&
          findItem(v, "ux0:data/emptyone") && findItem(v, "ux0:data/emptyone")->what == EmptyDir);
    const Item* big = findItem(v, "ux0:data/emu/rom.iso");
    TRUE_("TD4b", "tidy", "large files are shown but not offered; protected large files are not shown",
          big && big->what == Large && !big->offered && !findItem(v, "ux0:app/PCSE00120/eboot.bin") && !findItem(v, "ux0:video/big.mp4"));
  }
  {
    std::string s, d; const std::string tp = trashPath("20261205_110000", "ux0:data/PCSB00999/");
    TRUE_("TD5", "tidy", "trash path keeps the original path; manifest line round trip; bad lines refused",
          tp == "ux0:zerog_trash/20261205_110000/ux0/data/PCSB00999" && parseManifestLine(manifestLine("ux0:data/PCSB00999", tp), s, d) &&
          s == "ux0:data/PCSB00999" && d == tp && !parseManifestLine("no tab here", s, d) && !parseManifestLine("\tx", s, d) && !parseManifestLine("a\tb\tc", s, d));
  }
}
