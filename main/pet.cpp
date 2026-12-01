#include "pet.h"

#include <algorithm>

namespace pet {
namespace {
constexpr std::uint32_t kSleepDuration = 8 * 60 * 60;
constexpr std::uint32_t kUrgentToilet = 70 * kCareUnitsPerPoint;
constexpr std::uint32_t kFull = 100 * kCareUnitsPerPoint;
constexpr int kHungerPerSecond = 32;
constexpr int kToiletPerSecond = 24;
constexpr int kAwakeEnergyPerSecond = -25;
constexpr int kSleepingEnergyPerSecond = 50;
constexpr int kHappinessPerSecond = -8;
constexpr std::uint64_t kShakeDuration = 420;
constexpr int kStarReachDuration = 150;
constexpr int kStarReturnDuration = 200;
constexpr std::uint64_t kBeatInterval = 520;

void add_units(std::uint32_t& value, std::int64_t delta)
{
    value = static_cast<std::uint32_t>(std::clamp<std::int64_t>(value + delta, 0, kFull));
}

void add_points(std::uint32_t& value, int delta)
{
    add_units(value, static_cast<std::int64_t>(delta) * kCareUnitsPerPoint);
}

std::uint32_t seconds_until_urgent(std::uint32_t toilet)
{
    if (toilet >= kUrgentToilet) return 0;
    return (kUrgentToilet - toilet + kToiletPerSecond - 1) / kToiletPerSecond;
}

CareRecord make_record(Care care)
{
    const auto units = [](int points) { return static_cast<std::uint32_t>(points) * kCareUnitsPerPoint; };
    return {units(care.hunger), units(care.happiness), units(care.toilet), units(care.energy), care.best};
}
}

SaveData encode(const CareRecord& record)
{
    SaveData data{2};
    auto out = data.begin() + 1;
    const auto write = [&out](std::uint64_t value, unsigned bytes) {
        for (unsigned i = 0; i < bytes; ++i) {
            *out++ = static_cast<std::uint8_t>(value);
            value >>= 8;
        }
    };
    write(record.hunger, 4);
    write(record.happiness, 4);
    write(record.toilet, 4);
    write(record.energy, 4);
    write(record.best, 2);
    write(record.sleep_seconds, 4);
    write(record.utc_seconds, 8);
    return data;
}

bool decode(const std::uint8_t* data, std::size_t size, CareRecord& record)
{
    if (size == 7 && data[0] == 1) {
        if (std::any_of(data + 1, data + 5, [](int value) { return value > 100; })) return false;
        record = make_record({data[1], data[2], data[3], data[4],
                              static_cast<std::uint16_t>(data[5] | (data[6] << 8))});
        return true;
    }
    if (size != SaveData{}.size() || data[0] != 2) return false;
    const auto* in = data + 1;
    const auto read = [&in](unsigned bytes) {
        std::uint64_t value = 0;
        for (unsigned i = 0; i < bytes; ++i) value |= static_cast<std::uint64_t>(*in++) << (i * 8);
        return value;
    };
    CareRecord saved;
    saved.hunger = static_cast<std::uint32_t>(read(4));
    saved.happiness = static_cast<std::uint32_t>(read(4));
    saved.toilet = static_cast<std::uint32_t>(read(4));
    saved.energy = static_cast<std::uint32_t>(read(4));
    saved.best = static_cast<std::uint16_t>(read(2));
    saved.sleep_seconds = static_cast<std::uint32_t>(read(4));
    saved.utc_seconds = read(8);
    if (std::max({saved.hunger, saved.happiness, saved.toilet, saved.energy}) > kFull ||
        (saved.sleep_seconds != kAwake && saved.sleep_seconds >= kSleepDuration)) return false;
    record = saved;
    return true;
}

int band(int value)
{
    return value < 30 ? 0 : value < 70 ? 1 : 2;
}

unsigned FrameSequence::next()
{
    if (count_ <= 1) return 0;
    const unsigned result = index_;
    if (index_ == 0) forward_ = true;
    if (index_ + 1 == count_) forward_ = false;
    index_ = forward_ ? index_ + 1 : index_ - 1;
    return result;
}

Pet::Pet(Care care, std::uint64_t now)
    : Pet(make_record(care), now) {}

Pet::Pet(CareRecord record, std::uint64_t now)
    : life_(record), scene_(record.sleep_seconds == kAwake ? Scene::Home : Scene::Sleep),
      scene_at_(now), life_at_(now), awaiting_time_(record.utc_seconds != 0) {}

Care Pet::care() const
{
    const auto points = [](std::uint32_t value) { return static_cast<int>(value / kCareUnitsPerPoint); };
    return {points(life_.hunger), points(life_.happiness), points(life_.toilet), points(life_.energy), life_.best};
}

Expression Pet::home_expression() const
{
    const auto care = this->care();
    if (toilet_wake_) {
        return {selected_ < 0 ? Sweat : static_cast<Mood>(selected_), Cue::Toilet, true};
    }
    if (selected_ >= 0) return {static_cast<Mood>(selected_)};
    if (band(care.toilet) == 2) return {Sweat, Cue::Toilet, true};
    if (band(care.hunger) == 2) return {Please, Cue::Food, true};
    if (band(care.energy) == 0) return {Sleepy, Cue::LowBattery, true};
    if (band(care.happiness) == 0) return {Pout, Cue::Sad};
    if (band(care.toilet) == 1) return {Confused, Cue::Toilet};
    if (band(care.hunger) == 1) return {Think, Cue::Food};
    if (band(care.energy) == 1) return {Idle, Cue::Tired};
    return {band(care.happiness) == 2 ? Happy : automatic_pose_};
}

Expression Pet::expression(std::uint64_t now) const
{
    switch (scene_) {
    case Scene::Sleep: return {Sleepy};
    case Scene::Meal: return {Laugh};
    case Scene::Toilet: return {relieved(now) ? Happy : Confused};
    case Scene::Choose: return {Happy};
    case Scene::Play:
        if (game_ == Game::Stars) return {star_phase_ == StarPhase::Returning ? Happy : Idle};
        if (prompt_phase_ == PromptPhase::Feedback) return {prompt_correct_ ? Happy : Confused};
        if (game_ == Game::Faces) return {kMatchMoods[prompt_target_]};
        return {game_ == Game::Cookie ? Think : Idle};
    case Scene::Finish: return {Party};
    case Scene::Home: {
        const auto expression = home_expression();
        if (selected_ < 0 && expression.cue == Cue::None && petting(now)) return {Wink};
        return expression;
    }
    default:
        return {home_expression().mood};
    }
}

void Pet::hear(int mood, std::uint64_t now)
{
    if (scene_ != Scene::Home || mood < -1 || mood >= MoodCount || shake_need_cue(now)) return;
    selected_ = mood;
    react_until_ = 0;
    shake_until_ = 0;
    ++revision_;
}

void Pet::hear(Action action, std::uint64_t now, std::uint32_t entropy)
{
    if (!voice_enabled() || (scene_ == Scene::Sleep && action != Action::Wake) || shake_need_cue(now)) return;
    // The existing player phrase opens the game picker from home and care.
    if (action == Action::Manual && (scene_ == Scene::Home || scene_ == Scene::Care)) action = Action::Game;
    act(action, now, entropy);
}

void Pet::next_automatic_pose(std::uint32_t entropy)
{
    automatic_pose_ = static_cast<Mood>((automatic_pose_ + 1 + entropy % (MoodCount - 1)) % MoodCount);
    ++revision_;
}

bool Pet::rotates() const
{
    return scene_ == Scene::Home && selected_ < 0 && band(care().happiness) == 1 &&
           home_expression().cue == Cue::None;
}

bool Pet::can_start_care() const
{
    return scene_ == Scene::Home || scene_ == Scene::Care || scene_ == Scene::Games || scene_ == Scene::Choose;
}

std::uint64_t Pet::cue_shake_elapsed(std::uint64_t now) const
{
    return now < shake_until_ ? kShakeDuration - (shake_until_ - now) : kShakeDuration;
}

bool Pet::shake_need_cue(std::uint64_t now)
{
    if (scene_ != Scene::Home || home_expression().cue == Cue::None) return false;
    shake_until_ = now + kShakeDuration;
    ++revision_;
    return true;
}

void Pet::enter(Scene scene, std::uint64_t now)
{
    scene_ = scene;
    scene_at_ = now;
    react_until_ = 0;
    shake_until_ = 0;
    ++revision_;
}

void Pet::start_game(bool automatic, std::uint64_t now, std::uint32_t entropy)
{
    enter(Scene::Play, now);
    score_ = 0;
    auto_game_ = automatic;
    if (game_ != Game::Stars) {
        start_prompt(now, entropy);
        return;
    }
    star_ = entropy % kStars.size();
    star_phase_ = StarPhase::Ready;
    next_auto_star_ = now + 570 + entropy % 571;
}

void Pet::reach_for_star(std::uint64_t now, std::uint32_t entropy)
{
    star_phase_ = StarPhase::Reaching;
    star_phase_at_ = now;
    next_auto_star_ = now + 570 + entropy % 571;
    ++revision_;
}

Point Pet::game_avatar_offset(std::uint64_t now) const
{
    if (scene_ != Scene::Play || game_ != Game::Stars || star_phase_ == StarPhase::Ready) return {};

    constexpr Point center{kGameAvatar.x + kGameAvatar.width / 2, kGameAvatar.y + kGameAvatar.height / 2};
    const auto target = star();
    const Point offset{(target.x - center.x) * 2 / 3, (target.y - center.y) * 2 / 3};
    const bool returning = star_phase_ == StarPhase::Returning;
    const int duration = returning ? kStarReturnDuration : kStarReachDuration;
    const int elapsed = static_cast<int>(std::min<std::uint64_t>(now - star_phase_at_, duration));
    const int progress = returning ? duration - elapsed : elapsed;
    return {offset.x * progress / duration, offset.y * progress / duration};
}

void Pet::start_prompt(std::uint64_t now, std::uint32_t entropy)
{
    prompt_target_ = game_ == Game::Beat ? 1 : entropy % kMatchMoods.size();
    prompt_pick_ = -1;
    prompt_correct_ = false;
    prompt_phase_ = game_ == Game::Faces ? PromptPhase::Answer : PromptPhase::Preview;
    prompt_at_ = now + (game_ == Game::Beat ? kBeatInterval : game_ == Game::Cookie ? 780 : 440);
    ++revision_;
}

bool Pet::accepts_prompt() const
{
    return game_ != Game::Stars && (prompt_phase_ == PromptPhase::Answer ||
           (game_ == Game::Beat && prompt_phase_ != PromptPhase::Feedback));
}

void Pet::answer_prompt(int choice, std::uint64_t now)
{
    prompt_correct_ = prompt_phase_ == PromptPhase::Answer && choice == prompt_target_;
    prompt_pick_ = choice;
    if (prompt_correct_) ++score_;
    prompt_phase_ = PromptPhase::Feedback;
    prompt_at_ = now + 620;
    ++revision_;
}

void Pet::tick_prompt(std::uint64_t now, std::uint32_t entropy)
{
    if (now < prompt_at_) return;

    switch (prompt_phase_) {
    case PromptPhase::Preview:
        prompt_phase_ = game_ == Game::Beat ? PromptPhase::SecondBeat : PromptPhase::Answer;
        prompt_at_ = now + (game_ == Game::Beat ? kBeatInterval : 440);
        ++revision_;
        break;
    case PromptPhase::SecondBeat:
        prompt_phase_ = PromptPhase::Answer;
        prompt_pick_ = auto_game_ && entropy % 100 < 85 ? prompt_target_ : -1;
        prompt_at_ = now + (prompt_pick_ >= 0 ? 280 : kBeatInterval);
        ++revision_;
        break;
    case PromptPhase::Answer:
        if (game_ == Game::Beat) {
            answer_prompt(prompt_pick_, now);
        } else if (auto_game_) {
            const bool correct = entropy % 100 < 85;
            answer_prompt(correct ? prompt_target_ : (prompt_target_ + 1) % 3, now);
        }
        break;
    case PromptPhase::Feedback:
        start_prompt(now, entropy);
        break;
    }
}

void Pet::advance_life(std::uint64_t seconds, std::uint64_t now)
{
    const auto before = care();
    if (life_.sleep_seconds != kAwake) {
        const auto until_rested = kSleepDuration - life_.sleep_seconds;
        const auto until_toilet = seconds_until_urgent(life_.toilet);
        const auto slept = static_cast<std::uint32_t>(std::min<std::uint64_t>(seconds, std::min(until_rested, until_toilet)));
        add_units(life_.hunger, slept * kHungerPerSecond);
        add_units(life_.toilet, slept * kToiletPerSecond);
        add_units(life_.energy, slept * kSleepingEnergyPerSecond);
        life_.sleep_seconds += slept;
        seconds -= slept;
        if (slept == until_toilet || slept == until_rested) {
            toilet_wake_ = slept == until_toilet;
            if (slept == until_rested) life_.energy = kFull;
            life_.sleep_seconds = kAwake;
            enter(Scene::Home, now);
        }
    }

    // After fifty awake hours, even the slowest-changing need has reached its limit.
    const auto awake = static_cast<std::int64_t>(std::min<std::uint64_t>(seconds, 50 * 60 * 60));
    add_units(life_.hunger, awake * kHungerPerSecond);
    add_units(life_.toilet, awake * kToiletPerSecond);
    add_units(life_.energy, awake * kAwakeEnergyPerSecond);
    add_units(life_.happiness, awake * kHappinessPerSecond);
    if (!(before == care())) ++revision_;
}

void Pet::tick_life(std::uint64_t now)
{
    if (awaiting_time_) return;
    const auto seconds = (now - life_at_) / 1000;
    if (!seconds) return;
    life_at_ += seconds * 1000;
    if (life_.utc_seconds) life_.utc_seconds += seconds;
    advance_life(seconds, now);
}

void Pet::sync_time(std::uint64_t utc_seconds, std::uint64_t now)
{
    if (!utc_seconds || (life_.utc_seconds && !awaiting_time_)) return;
    if (awaiting_time_) {
        if (utc_seconds < life_.utc_seconds) return;
        const auto uptime = (now - life_at_) / 1000;
        const auto since_save = utc_seconds - life_.utc_seconds;
        advance_life(std::max(uptime, since_save), now);
        awaiting_time_ = false;
    } else {
        tick_life(now);
    }
    life_at_ = now;
    life_.utc_seconds = utc_seconds;
}

void Pet::settle_before_care(std::uint64_t now)
{
    if (awaiting_time_) {
        // Keep the action's causal order when the preceding wall-clock interval is unknown.
        awaiting_time_ = false;
        life_.utc_seconds = 0;
    }
    tick_life(now);
}

void Pet::act(Action action, std::uint64_t now, std::uint32_t entropy)
{
    switch (action) {
    case Action::Pet:
        if (scene_ != Scene::Home || shake_need_cue(now)) return;
        settle_before_care(now);
        add_points(life_.happiness, 8);
        react_until_ = now + 1100;
        ++revision_;
        break;
    case Action::Status:
        if (scene_ == Scene::Home) enter(Scene::Status, now);
        break;
    case Action::Care:
        if (scene_ == Scene::Home) enter(Scene::Care, now);
        break;
    case Action::Feed:
        if (can_start_care()) enter(Scene::Meal, now);
        break;
    case Action::Game:
        if (scene_ == Scene::Home || scene_ == Scene::Care) enter(Scene::Games, now);
        break;
    case Action::SelectStars:
    case Action::SelectCookie:
    case Action::SelectFaces:
    case Action::SelectBeat:
        if (scene_ == Scene::Games) {
            game_ = static_cast<Game>(static_cast<int>(action) - static_cast<int>(Action::SelectStars));
            enter(Scene::Choose, now);
        }
        break;
    case Action::Toilet:
        if (can_start_care()) {
            toilet_done_ = false;
            enter(Scene::Toilet, now);
        }
        break;
    case Action::Sleep:
        if (can_start_care()) {
            if ((now - life_at_) / 1000 >= seconds_until_urgent(life_.toilet)) {
                tick_life(now);
                toilet_wake_ = true;
                enter(Scene::Home, now);
            } else {
                settle_before_care(now);
                life_.sleep_seconds = 0;
                enter(Scene::Sleep, now);
            }
        }
        break;
    case Action::Wake:
        if (scene_ == Scene::Sleep) {
            settle_before_care(now);
            if (scene_ == Scene::Sleep) {
                life_.sleep_seconds = kAwake;
                enter(Scene::Home, now);
            }
        }
        break;
    case Action::Manual:
    case Action::Auto:
        if (scene_ == Scene::Choose) start_game(action == Action::Auto, now, entropy);
        break;
    case Action::Star:
        if (scene_ == Scene::Play && game_ == Game::Stars && !auto_game_ && star_phase_ == StarPhase::Ready &&
            elapsed(now) < kRoundDuration) reach_for_star(now, entropy);
        break;
    case Action::AnswerLeft:
    case Action::AnswerCenter:
    case Action::AnswerRight:
        if (scene_ == Scene::Play && !auto_game_ && accepts_prompt() && elapsed(now) < kRoundDuration) {
            const int choice = static_cast<int>(action) - static_cast<int>(Action::AnswerLeft);
            if (game_ != Game::Beat || choice == 1) answer_prompt(choice, now);
        }
        break;
    case Action::Back:
        if (scene_ == Scene::Choose) enter(Scene::Games, now);
        else if (scene_ == Scene::Games) enter(Scene::Care, now);
        else if (scene_ == Scene::Status || scene_ == Scene::Care ||
            scene_ == Scene::Play || scene_ == Scene::Finish) enter(Scene::Home, now);
        break;
    case Action::Home:
        if (scene_ == Scene::Status || scene_ == Scene::Care || scene_ == Scene::Games ||
            scene_ == Scene::Choose || scene_ == Scene::Finish) enter(Scene::Home, now);
        break;
    case Action::None:
        break;
    }
}

void Pet::tick(std::uint64_t now, std::uint32_t entropy)
{
    tick_life(now);
    switch (scene_) {
    case Scene::Home:
        if (react_until_ && now >= react_until_) {
            react_until_ = 0;
            ++revision_;
        }
        break;
    case Scene::Meal:
        if (elapsed(now) >= 1500) {
            settle_before_care(now);
            add_points(life_.hunger, -35);
            add_points(life_.happiness, 8);
            add_points(life_.toilet, 20);
            enter(Scene::Home, now);
        }
        break;
    case Scene::Toilet:
        if (relieved(now) && !toilet_done_) {
            settle_before_care(now);
            life_.toilet = 0;
            toilet_wake_ = false;
            toilet_done_ = true;
            ++revision_;
        }
        if (elapsed(now) >= 1850) enter(Scene::Home, now);
        break;
    case Scene::Play:
        if (game_ == Game::Stars && star_phase_ == StarPhase::Reaching) {
            if (now - star_phase_at_ >= kStarReachDuration) {
                star_phase_ = StarPhase::Returning;
                star_phase_at_ = now;
                ++score_;
                ++revision_;
            }
            break;
        }
        if (game_ == Game::Stars && star_phase_ == StarPhase::Returning) {
            if (now - star_phase_at_ < kStarReturnDuration) break;
            star_phase_ = StarPhase::Ready;
            star_ = (star_ + 1 + entropy % (kStars.size() - 1)) % kStars.size();
            ++revision_;
        }
        if (elapsed(now) >= kRoundDuration) {
            settle_before_care(now);
            if (!auto_game_ && game_ == Game::Stars) life_.best = std::max(life_.best, static_cast<std::uint16_t>(score_));
            add_points(life_.happiness, 25);
            add_points(life_.energy, -20);
            enter(Scene::Finish, now);
        } else if (game_ != Game::Stars) {
            tick_prompt(now, entropy);
        } else if (auto_game_ && now >= next_auto_star_) {
            reach_for_star(now, entropy);
        }
        break;
    default:
        break;
    }
}

Action Pet::hit(Point point) const
{
    if (point.x < 0 || point.x >= 466 || point.y < 0 || point.y >= 466) return Action::None;
    const auto dx = point.x - 233;
    const auto dy = point.y - 233;
    if (dx * dx + dy * dy > 233 * 233) return Action::None;
    switch (scene_) {
    case Scene::Home:
        if (kStatusButton.contains(point)) return Action::Status;
        if (kCareButton.contains(point)) return Action::Care;
        return kFaceTarget.contains(point) ? Action::Pet : Action::None;
    case Scene::Care: {
        constexpr std::array<Action, 4> actions{Action::Feed, Action::Game, Action::Toilet, Action::Sleep};
        for (unsigned index = 0; index < actions.size(); ++index) {
            if (kCareButtons[index].contains(point)) return actions[index];
        }
        break;
    }
    case Scene::Choose:
        if (kGameButtons[0].contains(point)) return Action::Manual;
        if (kGameButtons[1].contains(point)) return Action::Auto;
        break;
    case Scene::Games:
        for (unsigned index = 0; index < kGameSelection.size(); ++index) {
            if (kGameSelection[index].contains(point)) {
                return static_cast<Action>(static_cast<int>(Action::SelectStars) + index);
            }
        }
        break;
    case Scene::Play: {
        if (auto_game_) break;
        if (game_ != Game::Stars) {
            if (!accepts_prompt()) break;
            for (unsigned index = 0; index < kPromptButtons.size(); ++index) {
                if ((game_ != Game::Beat || index == 1) && kPromptButtons[index].contains(point)) {
                    return static_cast<Action>(static_cast<int>(Action::AnswerLeft) + index);
                }
            }
            break;
        }
        const auto x = point.x - star().x;
        const auto y = point.y - star().y;
        if (star_phase_ == StarPhase::Ready &&
            x * x + y * y <= kStarRadius * kStarRadius) return Action::Star;
        break;
    }
    case Scene::Sleep:
        return Action::Wake;
    case Scene::Status:
    case Scene::Finish:
        break;
    default:
        return Action::None;
    }
    return kBackButton.contains(point) ? Action::Back : Action::None;
}

}  // namespace pet
