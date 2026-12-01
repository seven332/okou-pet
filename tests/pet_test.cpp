#include "pet.h"

#include <cassert>
#include <cstdint>

using namespace pet;

void test_loop()
{
    FrameSequence three(3);
    for (unsigned frame : {0U, 1U, 2U, 1U, 0U, 1U, 2U, 1U, 0U}) {
        assert(three.next() == frame);
    }
    FrameSequence two(2);
    for (unsigned frame : {0U, 1U, 0U, 1U, 0U, 1U}) assert(two.next() == frame);
    FrameSequence long_clip(66);
    for (unsigned frame = 0; frame < 66; ++frame) assert(long_clip.next() == frame);
    for (int frame = 64; frame >= 0; --frame) assert(long_clip.next() == static_cast<unsigned>(frame));
    assert(long_clip.next() == 1);
}

void test_care_and_expressions()
{
    constexpr std::uint64_t start = 100;
    Pet pet({72,20,83,25,0}, start);
    assert(band(29) == 0 && band(30) == 1 && band(69) == 1 && band(70) == 2);
    assert(pet.expression(start).mood == Sweat);
    assert(pet.expression(start).cue == Cue::Toilet);
    assert(pet.expression(start).urgent);

    const auto before = pet.care();
    pet.act(Action::Pet, start + 100, 0);
    assert(pet.expression(start + 110).mood == Sweat);
    assert(pet.expression(start + 110).cue == Cue::Toilet);
    assert(pet.cue_shake_elapsed(start + 110) == 10);
    assert(!pet.petting(start + 110));
    assert(pet.care() == before);

    for (int mood : {-1, static_cast<int>(Happy)}) {
        pet.hear(mood, start + 120);
        assert(pet.cue_shake_elapsed(start + 120) == 0);
        assert(pet.expression(start + 121).mood == Sweat);
        assert(pet.care() == before);
    }
    for (auto action : {Action::Feed, Action::Game, Action::Toilet, Action::Sleep, Action::Status,
                        Action::Care, Action::Back, Action::Wake, Action::Manual, Action::Auto, Action::Pet}) {
        pet.hear(action, start + 130, 0);
        assert(pet.cue_shake_elapsed(start + 130) == 0);
        assert(pet.scene() == Scene::Home);
        assert(pet.expression(start + 131).mood == Sweat);
        assert(pet.expression(start + 131).cue == Cue::Toilet);
        assert(!pet.petting(start + 131));
        assert(pet.care() == before);
    }
    pet.act(Action::Status, start + 145, 0);
    assert(pet.scene() == Scene::Status);
    pet.act(Action::Back, start + 150, 0);
    pet.act(Action::Care, start + 160, 0);
    assert(pet.scene() == Scene::Care);
    pet.act(Action::Feed, start + 200, 0);
    pet.tick(start + 1700, 0);
    assert(pet.care().hunger == 37);
    assert(pet.care().happiness == 28);
    assert(pet.care().toilet == 100);
    assert(pet.expression(start + 1701).mood == Sweat);

    pet.act(Action::Toilet, start + 1800, 0);
    assert(pet.scene() == Scene::Toilet);
    assert(pet.expression(start + 1801).mood == Confused);
    pet.tick(start + 2580, 0);
    assert(pet.relieved(start + 2580));
    assert(pet.care().toilet == 0);
    assert(pet.expression(start + 2590).mood == Happy);
    pet.tick(start + 3650, 0);
    assert(pet.expression(start + 3651).mood == Sleepy);
    assert(pet.expression(start + 3651).cue == Cue::LowBattery);

    pet.act(Action::Sleep, start + 4000, 0);
    assert(pet.voice_enabled());
    pet.tick(start + 330000, 0);
    pet.act(Action::Wake, start + 330000, 0);
    assert(pet.care().energy == 100);
    assert(pet.expression(start + 330010).mood == Pout);
    assert(pet.expression(start + 330010).cue == Cue::Sad);

    Pet neutral(Care{}, 0);
    neutral.act(Action::Pet, 0, 0);
    assert(neutral.petting(5));
    assert(neutral.expression(5).mood == Wink);
    assert(neutral.care().happiness == 68);
    assert(neutral.expression(1100).mood == Idle);

    neutral.hear(Think, 1190);
    neutral.act(Action::Pet, 1200, 0);
    assert(neutral.petting(1205));
    assert(neutral.expression(1205).mood == Think);
    const auto painted = neutral.revision();
    neutral.tick(2299, 0);
    assert(neutral.revision() == painted);
    neutral.tick(2300, 0);
    assert(!neutral.petting(2300));
    assert(neutral.expression(2300).mood == Think);
    assert(neutral.revision() == painted + 1);
    neutral.tick(2301, 0);
    assert(neutral.revision() == painted + 1);
    neutral.hear(Action::Feed, 2310, 0);
    assert(neutral.scene() == Scene::Meal);
    neutral.tick(3810, 0);
    assert(neutral.expression(3810).mood == Think);
    neutral.hear(-1, 3820);
    assert(neutral.expression(3820).mood == Confused);
    assert(neutral.expression(3820).cue == Cue::Toilet);
}

void test_new_cue_takes_priority_over_petting()
{
    Pet pet({22,60,15,85,0}, 0);
    pet.act(Action::Pet, 899999, 0);
    assert(pet.expression(899999).mood == Wink);
    pet.tick(900000, 0);
    const auto before = pet.care();
    assert(pet.expression(900000).mood == Think);
    assert(pet.expression(900000).cue == Cue::Food);
    assert(!pet.expression(900000).urgent);
    pet.hear(Happy, 900001);
    assert(pet.expression(900001).mood == Think);
    assert(pet.expression(900001).cue == Cue::Food);
    assert(pet.care() == before);
    assert(pet.cue_shake_elapsed(900001) == 0);
    assert(pet.cue_shake_elapsed(900420) == 419);
    assert(pet.cue_shake_elapsed(900421) == 420);
}

void test_round_and_touch()
{
    Pet pet(Care{}, 0);
    assert(pet.hit({233,52}) == Action::Status);
    assert(pet.hit({233,395}) == Action::Care);
    assert(pet.hit({233,190}) == Action::Pet);
    assert(pet.hit({0,0}) == Action::None);
    pet.act(Action::Care, 10, 0);
    assert(pet.hit({162,238}) == Action::Feed);
    assert(pet.hit({290,238}) == Action::Game);
    assert(pet.hit({162,316}) == Action::Toilet);
    assert(pet.hit({290,316}) == Action::Sleep);
    pet.act(Action::Game, 20, 0);
    assert(pet.hit({158,188}) == Action::SelectStars);
    pet.act(Action::SelectStars, 30, 0);
    assert(pet.hit({165,333}) == Action::Manual);
    pet.act(Action::Manual, 50, 2);
    const auto star = pet.star();
    assert(pet.hit(star) == Action::Star);
    const auto resting = pet.game_avatar_offset(200);
    assert(resting.x == 0 && resting.y == 0);
    pet.act(Action::Star, 200, 2);
    pet.act(Action::Star, 250, 0);
    pet.tick(275, 0);
    const auto moving = pet.game_avatar_offset(275);
    assert(moving.x == 32 && moving.y == -31);
    assert(pet.star_visible() && pet.score() == 0 && pet.hit(star) == Action::None);
    assert(pet.star().x == star.x && pet.star().y == star.y);
    pet.tick(349, 0);
    assert(pet.star_visible() && pet.score() == 0 && pet.expression(349).mood == Idle);
    pet.tick(350, 0);
    const auto reach = pet.game_avatar_offset(350);
    assert(reach.x == 65 && reach.y == -63);
    assert(!pet.star_visible() && pet.score() == 1 && pet.expression(350).mood == Happy);
    pet.act(Action::Star, 400, 0);
    pet.tick(450, 0);
    const auto returning = pet.game_avatar_offset(450);
    assert(returning.x == moving.x && returning.y == moving.y);
    assert(!pet.star_visible() && pet.score() == 1);
    pet.tick(550, 2);
    const auto settled = pet.game_avatar_offset(550);
    assert(settled.x == 0 && settled.y == 0);
    assert(pet.star_visible() && pet.hit(pet.star()) == Action::Star);
    assert(star.x > pet.star().x && star.y < pet.star().y);

    pet.act(Action::Star, 20000, 0);
    pet.tick(20050, 0);
    assert(pet.scene() == Scene::Play && pet.star_visible() && pet.score() == 1);
    pet.tick(20150, 0);
    assert(pet.scene() == Scene::Play && !pet.star_visible() && pet.score() == 2);
    pet.tick(20350, 0);
    assert(pet.scene() == Scene::Finish);
    assert(pet.care().best == 2);
    assert(pet.care().energy == 65);
    assert(pet.care().happiness == 85);
    pet.act(Action::Back, 20400, 0);
    pet.act(Action::Game, 20420, 0);
    pet.act(Action::SelectStars, 20430, 0);
    pet.act(Action::Auto, 20450, 0);
    assert(pet.hit(pet.star()) == Action::None);
    pet.tick(21020, 0);
    pet.tick(21095, 0);
    assert(pet.star_visible() && pet.score() == 0);
    const auto auto_moving = pet.game_avatar_offset(21095);
    assert(auto_moving.x == -40 && auto_moving.y == -13);
    pet.tick(21170, 0);
    const auto auto_reach = pet.game_avatar_offset(21170);
    assert(auto_reach.x == -81 && auto_reach.y == -26);
    assert(!pet.star_visible() && pet.score() == 1);
    pet.tick(21370, 0);
    assert(pet.star_visible() && pet.score() == 1);
    pet.tick(21590, 0);
    pet.tick(21740, 0);
    assert(!pet.star_visible() && pet.score() == 2);
    pet.tick(21940, 0);
    pet.tick(40450, 0);
    assert(pet.care().best == 2);
    assert(pet.care().happiness == 100);
}

void test_voice_navigation()
{
    Pet pet(Care{}, 0);
    pet.hear(Action::Status, 10, 0);
    assert(pet.scene() == Scene::Status);
    pet.hear(Action::Back, 20, 0);
    assert(pet.scene() == Scene::Home);
    pet.hear(Action::Care, 30, 0);
    assert(pet.scene() == Scene::Care);
    pet.hear(Action::Back, 40, 0);
    assert(pet.scene() == Scene::Home);
    pet.hear(Action::Pet, 50, 0);
    assert(pet.petting(51));

    pet.hear(Action::Sleep, 60, 0);
    assert(pet.scene() == Scene::Sleep && pet.voice_enabled());
    pet.hear(Action::Feed, 70, 0);
    assert(pet.scene() == Scene::Sleep);
    pet.hear(Action::Wake, 80, 0);
    assert(pet.scene() == Scene::Home);

    pet.hear(Action::Manual, 90, 0);
    assert(pet.scene() == Scene::Games);
    pet.hear(Action::SelectStars, 95, 0);
    assert(pet.scene() == Scene::Choose);
    pet.hear(Action::Manual, 100, 5);
    assert(pet.scene() == Scene::Play && !pet.voice_enabled() && !pet.auto_game());
    assert(pet.star().x == kStars[5].x && pet.star().y == kStars[5].y);
    const auto playing = pet.revision();
    pet.hear(Action::Star, 110, 0);
    pet.hear(Action::Back, 120, 0);
    pet.hear(Happy, 130);
    assert(pet.scene() == Scene::Play && pet.score() == 0 && pet.revision() == playing);
    pet.act(Action::Star, 140, 0);
    pet.tick(290, 0);
    assert(pet.score() == 1);
    pet.tick(490, 0);
    pet.tick(20100, 0);
    assert(pet.scene() == Scene::Finish && pet.voice_enabled());
    pet.hear(Action::Back, 20110, 0);
    assert(pet.scene() == Scene::Home);

    Pet automatic(Care{}, 0);
    automatic.hear(Action::Game, 10, 0);
    automatic.hear(Action::SelectStars, 15, 0);
    automatic.hear(Action::Auto, 20, 0);
    assert(automatic.scene() == Scene::Play && automatic.auto_game() && !automatic.voice_enabled());
    automatic.act(Action::Back, 30, 0);
    assert(automatic.scene() == Scene::Home && automatic.voice_enabled());

    Pet menu(Care{}, 0);
    menu.hear(Action::Game, 10, 0);
    menu.hear(Action::SelectFaces, 20, 0);
    menu.hear(Action::Back, 30, 0);
    assert(menu.scene() == Scene::Games);
    menu.hear(Action::SelectCookie, 40, 0);
    menu.hear(Action::Home, 50, 0);
    assert(menu.scene() == Scene::Home);
}

void test_prompt_games()
{
    for (const bool automatic : {false, true}) {
        const auto mode = automatic ? Action::Auto : Action::Manual;

        Pet cookie(Care{}, 0);
        cookie.act(Action::Game, 10, 0);
        assert(cookie.hit({308,188}) == Action::SelectCookie);
        cookie.act(Action::SelectCookie, 20, 0);
        cookie.act(mode, 100, 0);
        assert(cookie.game() == Game::Cookie && cookie.prompt_phase() == PromptPhase::Preview);
        assert(cookie.hit({130,320}) == Action::None);
        cookie.tick(880, 0);
        assert(cookie.prompt_phase() == PromptPhase::Answer && !cookie.voice_enabled());
        assert(cookie.hit({130,320}) == (automatic ? Action::None : Action::AnswerLeft));
        if (automatic) cookie.tick(1320, 0);
        else cookie.act(Action::AnswerLeft, 1320, 0);
        assert(cookie.score() == 1 && cookie.prompt_correct() && cookie.prompt_pick() == 0);
        cookie.act(Action::AnswerLeft, 1321, 0);
        assert(cookie.score() == 1);
        cookie.tick(1940, 2);
        assert(cookie.prompt_phase() == PromptPhase::Preview && cookie.prompt_target() == 2);
        cookie.tick(20100, 0);
        assert(cookie.scene() == Scene::Finish && cookie.care().best == 0 && cookie.care().energy == 65);

        Pet faces(Care{}, 0);
        faces.hear(Action::Game, 10, 0);
        assert(faces.hit({158,280}) == Action::SelectFaces);
        faces.hear(Action::SelectFaces, 20, 0);
        faces.hear(mode, 100, 1);
        assert(faces.game() == Game::Faces && faces.expression(100).mood == Wink);
        faces.hear(Action::AnswerCenter, 110, 0);
        assert(faces.score() == 0);
        if (automatic) faces.tick(540, 99);
        else faces.act(Action::AnswerLeft, 540, 0);
        assert(faces.score() == 0 && faces.expression(540).mood == Confused);
        faces.tick(1160, 2);
        assert(faces.expression(1160).mood == Think);
        if (automatic) faces.tick(1600, 0);
        else faces.act(Action::AnswerRight, 1600, 0);
        assert(faces.score() == 1 && faces.expression(1600).mood == Happy);

        Pet beat(Care{}, 0);
        beat.act(Action::Game, 10, 0);
        assert(beat.hit({308,280}) == Action::SelectBeat);
        beat.act(Action::SelectBeat, 20, 0);
        beat.act(mode, 100, 0);
        assert(beat.prompt_phase() == PromptPhase::Preview && beat.hit({130,320}) == Action::None);
        if (!automatic) {
            beat.act(Action::AnswerCenter, 200, 0);
            assert(beat.early_beat() && beat.score() == 0);
            beat.tick(820, 0);
        }
        const int first = automatic ? 100 : 820;
        beat.tick(first + 520, 0);
        assert(beat.prompt_phase() == PromptPhase::SecondBeat);
        beat.tick(first + 1040, 0);
        assert(beat.prompt_phase() == PromptPhase::Answer);
        if (automatic) beat.tick(first + 1320, 0);
        else beat.act(Action::AnswerCenter, first + 1320, 0);
        assert(beat.score() == 1 && !beat.early_beat());
        beat.tick(first + 1940, 0);
        beat.tick(first + 2460, 0);
        beat.tick(first + 2980, 99);
        beat.tick(first + 3499, 0);
        assert(beat.prompt_phase() == PromptPhase::Answer && beat.score() == 1);
        beat.tick(first + 3500, 0);
        assert(beat.prompt_phase() == PromptPhase::Feedback && beat.score() == 1);
        assert(beat.prompt_pick() == -1 && !beat.early_beat());
        beat.act(Action::Back, first + 3510, 0);
        assert(beat.scene() == Scene::Home && beat.care() == Care{});
    }
}

void test_time_and_save()
{
    Pet pet(Care{}, 0);
    pet.tick(900000, 0);
    assert((pet.care() == Care{28,56,20,81,0}));
    pet.act(Action::Sleep, 900000, 0);
    pet.tick(1800000, 0);
    assert(pet.care().hunger == 28);
    pet.act(Action::Wake, 1800000, 0);
    pet.tick(2699999, 0);
    assert(pet.care().hunger == 28);
    pet.tick(2700000, 0);
    assert((pet.care() == Care{36,52,25,96,0}));

    const Care original{100,20,30,0,404};
    SaveData data = encode(original);
    Care restored;
    assert(decode(data, restored));
    assert(restored == original);
    data[0] = 7;
    assert(!decode(data, restored));
    data = encode(original);
    data[1] = 101;
    assert(!decode(data, restored));
    assert(restored == original);
}

int main()
{
    test_loop();
    test_care_and_expressions();
    test_new_cue_takes_priority_over_petting();
    test_round_and_touch();
    test_voice_navigation();
    test_prompt_games();
    test_time_and_save();
}
