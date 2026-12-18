#include "game/roster_table.h"

#include <cctype>
#include <cstring>

namespace hctp {

namespace {

constexpr RosterEntry kRoster[] = {
    {0x00, "the_rock",           "The Rock"},
    {0x01, "stone_cold",         "Stone Cold Steve Austin"},
    {0x02, "triple_h",           "Triple H"},
    {0x03, "undertaker",         "Undertaker"},
    {0x04, "rob_van_dam",        "Rob Van Dam"},
    {0x05, "kurt_angle",         "Kurt Angle"},
    {0x06, "chris_jericho",      "Chris Jericho"},
    {0x07, "kane",               "Kane"},
    {0x08, "booker_t",           "Booker T"},
    {0x09, "chris_benoit",       "Chris Benoit"},
    {0x10, "edge",               "Edge"},
    {0x11, "christian",          "Christian"},
    {0x12, "matt_hardy",         "Matt Hardy"},
    {0x14, "lita",               "Lita"},
    {0x15, "bubba_ray",          "Bubba Ray Dudley"},
    {0x16, "dvon",               "D-Von Dudley"},
    {0x18, "rikishi",            "Rikishi"},
    {0x19, "scott_steiner",      "Scott Steiner"},
    {0x20, "shane_mcmahon",      "Shane McMahon"},
    {0x21, "vince_mcmahon",      "Vince McMahon"},
    {0x22, "eric_bischoff",      "Eric Bischoff"},
    {0x23, "rey_mysterio",       "Rey Mysterio"},
    {0x25, "brock_lesnar",       "Brock Lesnar"},
    {0x26, "big_show",           "Big Show"},
    {0x27, "trish_stratus",      "Trish Stratus"},
    {0x28, "tajiri",             "Tajiri"},
    {0x29, "randy_orton",        "Randy Orton"},
    {0x30, "lance_storm",        "Lance Storm"},
    {0x31, "stacy_keibler",      "Stacy Keibler"},
    {0x34, "rico",               "Rico"},
    {0x37, "chavo_guerrero",     "Chavo Guerrero"},
    {0x38, "victoria",           "Victoria"},
    {0x39, "john_cena",          "John Cena"},
    {0x40, "hurricane",          "The Hurricane"},
    {0x42, "torrie_wilson",      "Torrie Wilson"},
    {0x44, "eddie_guerrero",     "Eddie Guerrero"},
    {0x45, "shawn_michaels",     "Shawn Michaels"},
    {0x46, "goldust",            "Goldust"},
    {0x47, "goldberg",           "Goldberg"},
    {0x48, "sable",              "Sable"},
    {0x50, "stephanie_mcmahon",  "Stephanie McMahon"},
    {0x52, "jim_ross",           "Jim Ross"},
    {0x53, "jerry_lawler",       "Jerry Lawler"},
    {0x55, "linda_mcmahon",      "Linda McMahon"},
    {0x56, "sean_ohaire",        "Sean O'Haire"},
    {0x58, "sgt_slaughter",      "Sgt. Slaughter"},
    {0x59, "rodney_mack",        "Rodney Mack"},
    {0x60, "batista",            "Batista"},
    {0x61, "ric_flair",          "Ric Flair"},
    {0x62, "val_venis",          "Val Venis"},
    {0x63, "the_rock_classic",   "The Rock (Classic)"},
    {0x64, "a_train",            "A-Train"},
    {0x65, "tazz",               "Tazz"},
    {0x66, "kevin_nash",         "Kevin Nash"},
    {0x67, "steven_richards",    "Steven Richards"},
    {0x68, "roddy_piper",        "Roddy Piper"},
    {0x69, "ted_dibiase",        "Ted DiBiase"},
    {0x70, "jimmy_snuka",        "Jimmy Snuka"},
    {0x71, "sho_funaki",         "Funaki"},
    {0x72, "undertaker_classic", "Undertaker (Classic)"},
    {0x73, "shelton_benjamin",   "Shelton Benjamin"},
    {0x74, "charlie_haas",       "Charlie Haas"},
    {0x75, "animal",             "Animal"},
    {0x76, "hawk",               "Hawk"},
    {0x79, "iron_sheik",         "Iron Sheik"},
    {0x80, "nikolai_volkoff",    "Nikolai Volkoff"},
    {0x81, "george_steele",      "George Steele"},
    {0x82, "hillbilly_jim",      "Hillbilly Jim"},
    {0x83, "rhyno",              "Rhyno"},
    {0x84, "jazz",               "Jazz"},
    {0x85, "ultimo_dragon",      "Ultimo Dragon"},
};

std::string NormKey(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        if (c == ' ' || c == '-') out.push_back('_');
        else if (std::isalnum(c) || c == '_') out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

}  // namespace

const std::vector<ModTargetSlot>& ModTargetSlots() {
    static const std::vector<ModTargetSlot> slots = [] {
        std::vector<ModTargetSlot> v;
        v.reserve(std::size(kRoster));
        for (const auto& r : kRoster) {
            v.push_back(ModTargetSlot{r.id, r.name});
        }
        return v;
    }();
    return slots;
}

int FindWrestlerBaseById(const std::string& target_id) {
    if (target_id.empty()) return -1;
    const std::string norm = NormKey(target_id);
    for (const auto& r : kRoster) {
        if (norm == r.id || norm == NormKey(r.name)) {
            return static_cast<int>(r.base_id);
        }
    }
    if (norm.size() == 2 || norm.size() == 4) {
        uint32_t v = 0;
        for (char c : norm) {
            v <<= 4;
            if (c >= '0' && c <= '9') v |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<uint32_t>(10 + c - 'a');
            else return -1;
        }
        return static_cast<int>(norm.size() == 4 ? (v >> 8) : v);
    }
    return -1;
}

const char* FindWrestlerNameByBase(uint8_t base_id) {
    for (const auto& r : kRoster) {
        if (r.base_id == base_id) return r.name;
    }
    return nullptr;
}

}  // namespace hctp
