#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace pet {

enum Mood {
    Idle, Happy, Nod, Shake, Sleepy, Surprise, Think, Shy, Laugh, Wink, Angry,
    Cry, Pout, Confused, Sweat, Party, Cool, Please, Kiss, Dizzy, Focus, Sorry, Faint,
    MoodCount
};

enum class Scene { Home, Status, Care, Games, Choose, Meal, Toilet, Sleep, Play, Finish };
enum class Action {
    None, Pet, Status, Care, Feed, Game, Toilet, Sleep, Wake, Manual, Auto, Star, Back,
    SelectStars, SelectCookie, SelectFaces, SelectBeat, AnswerLeft, AnswerCenter, AnswerRight, Home
};
enum class Game { Stars, Cookie, Faces, Beat };
enum class PromptPhase { Preview, SecondBeat, Answer, Feedback };
enum class Cue { None, Food, Sad, Toilet, Tired, LowBattery };

struct Point { int x; int y; };

struct Rect {
    int x;
    int y;
    int width;
    int height;

    bool contains(Point point) const
    {
        return point.x >= x && point.x < x + width && point.y >= y && point.y < y + height;
    }
};

inline constexpr Rect kStatusButton{181, 32, 104, 50};
inline constexpr Rect kCareButton{170, 369, 126, 58};
inline constexpr Rect kBackButton{181, 385, 104, 52};
inline constexpr Rect kFaceTarget{67, 93, 332, 265};
inline constexpr std::array<Rect, 4> kCareButtons{{
    {112, 204, 112, 71}, {242, 204, 112, 71},
    {112, 286, 112, 71}, {242, 286, 112, 71},
}};
inline constexpr std::array<Rect, 2> kGameButtons{{{110, 301, 114, 65}, {242, 301, 114, 65}}};
inline constexpr std::array<Rect, 4> kGameSelection{{
    {91, 148, 134, 83}, {241, 148, 134, 83},
    {91, 244, 134, 83}, {241, 244, 134, 83},
}};
inline constexpr std::array<Rect, 3> kPromptButtons{{{91, 287, 88, 69}, {189, 287, 88, 69}, {287, 287, 88, 69}}};
inline constexpr std::array<Mood, 3> kMatchMoods{Happy, Wink, Think};
inline constexpr Rect kGameAvatar{128, 137, 210, 210};
inline constexpr std::array<Point, 8> kStars{{
    {111,202}, {133,147}, {331,147}, {356,205}, {332,312}, {132,315}, {231,159}, {255,332}
}};
inline constexpr int kStarRadius = 41;
inline constexpr std::uint64_t kRoundDuration = 20000;

struct Care {
    int hunger = 20;
    int happiness = 60;
    int toilet = 15;
    int energy = 85;
    std::uint16_t best = 0;

    bool operator==(const Care& other) const
    {
        return hunger == other.hunger && happiness == other.happiness &&
               toilet == other.toilet && energy == other.energy && best == other.best;
    }
};

inline constexpr std::uint32_t kCareUnitsPerPoint = 14400;
inline constexpr std::uint32_t kAwake = UINT32_MAX;

struct CareRecord {
    std::uint32_t hunger = 20 * kCareUnitsPerPoint;
    std::uint32_t happiness = 60 * kCareUnitsPerPoint;
    std::uint32_t toilet = 15 * kCareUnitsPerPoint;
    std::uint32_t energy = 85 * kCareUnitsPerPoint;
    std::uint16_t best = 0;
    std::uint32_t sleep_seconds = kAwake;
    std::uint64_t utc_seconds = 0;
};

using SaveData = std::array<std::uint8_t, 31>;
SaveData encode(const CareRecord& record);
bool decode(const std::uint8_t* data, std::size_t size, CareRecord& record);
int band(int value);

class FrameSequence {
public:
    explicit FrameSequence(unsigned count = 1) : count_(count) {}
    unsigned next();

private:
    unsigned count_;
    unsigned index_ = 0;
    bool forward_ = true;
};

struct Expression {
    Mood mood;
    Cue cue = Cue::None;
    bool urgent = false;
};

class Pet {
public:
    Pet(Care care, std::uint64_t now);
    Pet(CareRecord record, std::uint64_t now);
    void act(Action action, std::uint64_t now, std::uint32_t entropy);
    void tick(std::uint64_t now, std::uint32_t entropy);
    void hear(int mood, std::uint64_t now);
    void hear(Action action, std::uint64_t now, std::uint32_t entropy);
    void next_automatic_pose(std::uint32_t entropy);
    Action hit(Point point) const;
    Expression expression(std::uint64_t now) const;

    Care care() const;
    const CareRecord& record() const { return life_; }
    bool awaiting_time() const { return awaiting_time_; }
    void sync_time(std::uint64_t utc_seconds, std::uint64_t now);
    Scene scene() const { return scene_; }
    int score() const { return score_; }
    bool auto_game() const { return auto_game_; }
    Game game() const { return game_; }
    PromptPhase prompt_phase() const { return prompt_phase_; }
    int prompt_target() const { return prompt_target_; }
    int prompt_pick() const { return prompt_pick_; }
    bool prompt_correct() const { return prompt_correct_; }
    bool early_beat() const { return game_ == Game::Beat && prompt_pick_ == 1 && !prompt_correct_; }
    Point star() const { return kStars[star_]; }
    bool star_visible() const { return star_phase_ != StarPhase::Returning; }
    Point game_avatar_offset(std::uint64_t now) const;
    bool voice_enabled() const { return scene_ != Scene::Play; }
    bool rotates() const;
    bool petting(std::uint64_t now) const { return scene_ == Scene::Home && now < react_until_; }
    bool relieved(std::uint64_t now) const { return scene_ == Scene::Toilet && now - scene_at_ >= 780; }
    std::uint64_t elapsed(std::uint64_t now) const { return now - scene_at_; }
    std::uint64_t cue_shake_elapsed(std::uint64_t now) const;
    unsigned revision() const { return revision_; }

private:
    enum class StarPhase { Ready, Reaching, Returning };

    void enter(Scene scene, std::uint64_t now);
    void start_game(bool automatic, std::uint64_t now, std::uint32_t entropy);
    void reach_for_star(std::uint64_t now, std::uint32_t entropy);
    void start_prompt(std::uint64_t now, std::uint32_t entropy);
    void answer_prompt(int choice, std::uint64_t now);
    void tick_prompt(std::uint64_t now, std::uint32_t entropy);
    bool accepts_prompt() const;
    bool can_start_care() const;
    bool shake_need_cue(std::uint64_t now);
    Expression home_expression() const;
    void advance_life(std::uint64_t seconds, std::uint64_t now);
    void tick_life(std::uint64_t now);
    void settle_before_care(std::uint64_t now);

    CareRecord life_;
    Scene scene_ = Scene::Home;
    std::uint64_t scene_at_;
    std::uint64_t life_at_;
    bool awaiting_time_;
    bool toilet_wake_ = false;
    std::uint64_t react_until_ = 0;
    std::uint64_t shake_until_ = 0;
    std::uint64_t next_auto_star_ = 0;
    unsigned revision_ = 0;
    Mood automatic_pose_ = Idle;
    int selected_ = -1;
    int score_ = 0;
    Game game_ = Game::Stars;
    PromptPhase prompt_phase_ = PromptPhase::Preview;
    std::uint64_t prompt_at_ = 0;
    int prompt_target_ = 0;
    int prompt_pick_ = -1;
    bool prompt_correct_ = false;
    unsigned star_ = 0;
    StarPhase star_phase_ = StarPhase::Ready;
    std::uint64_t star_phase_at_ = 0;
    bool auto_game_ = false;
    bool toilet_done_ = false;
};

}  // namespace pet
