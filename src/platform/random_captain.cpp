// The captain select's RANDOM (issue #277): the blue button on a side's PDA
// and + on its player's controller (tweak patch 0144). The jumps themselves are
// captain_shuffle.h; here they light the screen's own portraits the way a hand
// over them does, so the screen draws them, and end in its own pick.
#if !defined(MSCHARGED_NATIVE) || !defined(MSCHARGED_GAME_MODULE) || !defined(MSCHARGED_TWEAKS)
#error The random captain belongs to the isolated original game module with tweaks
#endif

#include "platform/captain_shuffle.h"

#include "Game/FE/FEAudio.h"
#include "Game/FE/feFinderDefault_impl.h"
#include "Game/FE/feFinderFind_impl.h"
#include "Game/FE/feInlineHasher.h"
#include "Game/FE/feInput.h"
#include "Game/FE/feTextureResource.h"
#include "Game/FE/tlComponent.h"
#include "Game/FE/tlComponentInstance.h"
#include "Game/FE/tlImageInstance.h"
#include "Game/FE/tlSlide.h"
#include "Game/FE/tlTextInstance.h"
#include "Game/GameInfo.h"
#include "Game/SH/SHChooseCaptains.h"
#include "NL/nlDLRing.h"
#include "mscharged_random_captain.h"
#include "types.h"

#include <revolution/os.h>

#include <cstdint>

namespace
{
using mscharged::platform::CaptainShuffle;

constexpr int kSides = 2, kPads = 4;
constexpr int kPlusButton = 0x30; // FEInput's number of the Wii Remote's +
constexpr const char* kButtonSlides[] = {"off", "over", "down"};

// The sidekick select's sounds: its RANDOM button pressed, a button under a
// hand; and this screen's for a hand on a portrait, one for each player.
constexpr unsigned long kPressSound = 0x970D6164, kOverSound = 0xAA73EF35, kPortraitSound = 0xA183DBCD;

// The front end's pictures of the button (the sidekick select's RANDOM, 128 x
// 64) and of + (the Home page's, 128 x 128); a scale of 1 is 100 units.
constexpr unsigned long kButtonTexture = 0x08FE9202, kPlusTexture = 0x93B1C29F;
constexpr float kButtonWidth = 1.28f, kButtonHeight = 0.64f;
constexpr float kPlusScale = 0.27f;
// Where + sits from the button's middle, its upper left corner; the corner of
// a button under a hand or pressed, which is larger, is further out.
constexpr float kPlusLeft = -49.0f, kPlusUp = 11.0f, kLarger = 1.25f;
FETextureResource sButtonPicture, sPlusPicture;

// The button's own picture and size, CHANGE CAPTAIN's, from when it is first
// changed.
FETextureResource* sChangePicture[kSides];
feVector3 sChangeScale[kSides];

struct Side
{
    CaptainShuffle shuffle;
    int pad = -1;     // whose hand started it
    int lit = -1;     // the portrait it lights
    int shown = -1;   // the portrait on the big screen
    int last = -1;    // the side's one before
} sSides[kSides];

// The side each player picked a captain for last.
int sPicked[kPads] = {-1, -1, -1, -1};

bool MakePicture(FETextureResource& picture, unsigned long texture)
{
    picture.m_bValid = false;
    const unsigned long made = FrontEndPicture(texture);
    if (made == 0) return false;
    picture.SetTextureHandle(made);
    picture.m_hashID = made;
    picture.m_bValid = true;
    return true;
}

// + over the button: the screen's OK button, which it always hides, with its
// picture. It moves with the PDA as the button does.
void ShowPlus(ChooseCaptainsSceneV2* scene, int side, bool shows)
{
    TLComponentInstance* plus = scene->mOkButtonInstances[side];
    plus->SetVisible(shows && sPlusPicture.m_bValid);
    if (!plus->IsVisible()) return;
    // Drawn over the button: the first of a slide's parts is in front.
    TLSlide* pda = scene->mPDALayers[side]->GetActiveSlide();
    TLInstance* button = scene->mSelectButtonInstances[side];
    if (pda->pChildren != nullptr && button->m_next == plus)
    {
        nlDLRingRemove<TLInstance>(&pda->pChildren, plus);
        nlDLRingAddStart<TLInstance>(&pda->pChildren, plus);
    }
    const feVector3& at = plus->GetAssetPosition();
    const feVector3& from = button->GetAssetPosition();
    for (const char* slide : kButtonSlides)
    {
        TLInstance* group = FEFinder<TLInstance, 5>::Find(plus, slide, "okbutton");
        TLInstance* text = FEFinder<TLInstance, 3>::Find(group, "ok");
        TLImageInstance* image = FEFinder<TLImageInstance, 2>::Find(group, "button_ok");
        if (group == nullptr || image == nullptr) continue;
        if (text != nullptr) text->SetVisible(false);
        const feVector3& scale = group->GetScale();
        const float corner = slide == kButtonSlides[0] ? 1.0f : kLarger;
        image->SetTextureResource(&sPlusPicture);
        image->SetAssetScale(kPlusScale, kPlusScale, 1.0f);
        image->SetAssetPosition((from.f.x + kPlusLeft * corner - at.f.x) / scale.f.x,
            (from.f.y + kPlusUp * corner - at.f.y) / scale.f.y, 0.0f);
    }
}

// RANDOM as it is (one of kButtonSlides), with its +.
void SetButton(ChooseCaptainsSceneV2* scene, int side, const char* slide)
{
    scene->mSelectButtonInstances[side]->SetActiveSlide(slide, true, false);
    if (scene->mOkButtonInstances[side]->IsVisible()) scene->mOkButtonInstances[side]->SetActiveSlide(slide, true, false);
}

// The PDA's one button: RANDOM while its side chooses, CHANGE CAPTAIN after.
void ShowButton(ChooseCaptainsSceneV2* scene, int side, bool random)
{
    TLComponentInstance* button = scene->mSelectButtonInstances[side];
    for (const char* slide : kButtonSlides)
    {
        TLTextInstance* text = FEFinder<TLTextInstance, 3>::FindOrDefault(button, slide, "Group", "select text");
        TLImageInstance* image = FEFinder<TLImageInstance, 2>::FindOrDefault(button, slide, "Group", "button_select");
        text->SetStringId(random ? "RANDOM" : "CHANGE_CAPTAIN");
        if (!sButtonPicture.m_bValid) continue; // the red button says RANDOM too
        if (sChangePicture[side] == nullptr)
        {
            sChangePicture[side] = image->m_pTextureResource;
            sChangeScale[side] = image->GetAssetScale();
        }
        image->SetTextureResource(random ? &sButtonPicture : sChangePicture[side]);
        const feVector3& scale = sChangeScale[side];
        if (random) image->SetAssetScale(kButtonWidth, kButtonHeight, 1.0f);
        else image->SetAssetScale(scale.f.x, scale.f.y, scale.f.z);
    }
    button->SetVisible(true);
    ShowPlus(scene, side, random);
    scene->SetSelectButtonBounds(side);
}

// A portrait's captain on the side's big screen, as a hand on it shows him; in
// the Cup the captain's story on the other one too.
void ShowCaptain(ChooseCaptainsSceneV2* scene, int side, int portrait)
{
    const int captain = RandomCaptainAt(portrait);
    if (scene->mSceneType == ChooseCaptainsSceneV2::ST_STRIKER_CUP)
    {
        scene->mCaptainComponents[1].SetDisplayMode(captain == -1 ? CHARACTER_PDA_CAPTAIN_ATTRIBUTES : CHARACTER_PDA_DESCRIPTION);
        scene->mCaptainComponents[1].SetCaptainInfo(captain, sSides[side].pad, 1);
    }
    scene->mCaptainComponents[side].SetCaptainInfo(captain, sSides[side].pad, 1);
}

void Light(ChooseCaptainsSceneV2* scene, int side, int portrait)
{
    Side& now = sSides[side];
    if (now.lit != -1) scene->mCaptainButtons[now.lit].SetPointerState(POINTER_BUTTON_NORMAL, now.pad);
    if (portrait != -1)
    {
        if (portrait != now.lit) scene->mCaptainInstances[portrait]->SetActiveSlide("over", true, false);
        scene->mCaptainButtons[portrait].SetPointerState(POINTER_BUTTON_HOVER, now.pad);
    }
    now.lit = portrait;
}

void Start(ChooseCaptainsSceneV2* scene, int side, int pad)
{
    Side& now = sSides[side];
    if (!now.shuffle.Start(RandomCaptainChoices(scene, side), now.last, std::uint64_t(OSGetTime()) * 4 + unsigned(pad))) return;
    now.pad = pad;
    now.lit = now.shown = -1;
    // The player's hand lets go of everything; from now on the light has it.
    for (int i = 0; i < CaptainShuffle::kPortraits; ++i) scene->mCaptainButtons[i].SetPointerState(POINTER_BUTTON_NORMAL, pad);
    scene->mSelectButtons[side].ResetPointerStates();
    SetButton(scene, side, "down");
    ShowCaptain(scene, side, -1);
}

// The side + is for when its player chooses for none: the one whose button
// their hand is on, else the one they picked last (it rolls again), else the
// first without a captain, HOME before AWAY. -1 when there is none for them.
int SideForPlus(ChooseCaptainsSceneV2* scene, int pad)
{
    // In the Cup and online a player has one team.
    const bool one = scene->mSceneType == ChooseCaptainsSceneV2::ST_STRIKER_CUP || GameInfoManager::Instance()->IsOnline();
    const int sides = one ? 1 : kSides;
    for (int side = 0; side < sides; ++side)
        if (scene->mSidePads[side] == -1 && scene->mSelectButtons[side].GetPointerState(pad) == POINTER_BUTTON_HOVER) return side;
    const int picked = sPicked[pad];
    if (picked >= 0 && picked < sides && scene->mSidePads[picked] == -1) return picked;
    for (int side = 0; side < sides; ++side)
        if (scene->mSidePads[side] == -1 && !scene->mConfirmed[side]) return side;
    return one && scene->mSidePads[0] == -1 ? 0 : -1;
}
} // namespace

void RandomCaptainBegin(const ChooseCaptainsSceneV2* scene, bool back)
{
    sButtonPicture.m_bValid = sPlusPicture.m_bValid = false;
    for (int side = 0; side < kSides; ++side)
    {
        sSides[side] = Side();
        sSides[side].last = scene->mSelectedCaptains[side];
        sChangePicture[side] = nullptr;
    }
    if (back) return;
    for (int& picked : sPicked) picked = -1;
}

void RandomCaptainReady()
{
    MakePicture(sButtonPicture, kButtonTexture);
    MakePicture(sPlusPicture, kPlusTexture);
}

void RandomCaptainChoosing(ChooseCaptainsSceneV2* scene, int side)
{
    ShowButton(scene, side, true);
    SetButton(scene, side, "off");
}

void RandomCaptainPicked(ChooseCaptainsSceneV2* scene, int side, int pad)
{
    ShowButton(scene, side, false);
    sSides[side].last = scene->mSelectedCaptains[side];
    if (pad >= 0 && pad < kPads) sPicked[pad] = side;
}

void RandomCaptainPointer(ChooseCaptainsSceneV2* scene, int pad, int side, RandomCaptainPointerEvent event)
{
    if (RandomCaptainRuns(side)) return;
    FEPointerButton& button = scene->mSelectButtons[side];
    switch (event)
    {
    case RANDOM_CAPTAIN_POINTER_OVER:
        if (button.GetPointerState(pad) != POINTER_BUTTON_NORMAL) return;
        SetButton(scene, side, "over");
        FEAudio::PlayAnimAudioEvent(kOverSound, 0, 0, true);
        button.SetPointerState(POINTER_BUTTON_HOVER, pad);
        button.PlayHoverFeedback(pad);
        break;
    case RANDOM_CAPTAIN_POINTER_LEAVES:
        SetButton(scene, side, "off");
        button.SetPointerState(POINTER_BUTTON_NORMAL, pad);
        break;
    case RANDOM_CAPTAIN_POINTER_PRESSES:
        FEAudio::PlayAnimAudioEvent(kPressSound, 0, 0, true);
        Start(scene, side, pad);
        break;
    }
}

void RandomCaptainPlus(ChooseCaptainsSceneV2* scene, int pad)
{
    if (!g_pFEInput->JustPressed((eFEINPUT_PAD)pad, kPlusButton, true, 0)) return;
    int side = scene->GetSide(pad);
    if (side != -1)
    {
        RandomCaptainPointer(scene, pad, side, RANDOM_CAPTAIN_POINTER_PRESSES);
        return;
    }
    side = SideForPlus(scene, pad);
    if (side == -1) return;
    // As CHOOSE CAPTAIN or CHANGE CAPTAIN does, with its sound.
    scene->OnSelectPointerPress(pad, (void*)(std::uintptr_t)side);
    if (scene->GetSide(pad) == side) Start(scene, side, pad);
}

void RandomCaptainUpdate(ChooseCaptainsSceneV2* scene, float dt)
{
    // The portraits still come in: the light waits for them.
    const TLSlide* portraits = scene->mCaptainsLayer->GetActiveSlide();
    if (portraits->GetCurrentTime() < portraits->GetStartTime() + portraits->GetDuration()) dt = 0.0f;
    for (int side = 0; side < kSides; ++side)
    {
        Side& now = sSides[side];
        if (!now.shuffle.Running()) continue;
        const CaptainShuffle::Frame frame = scene->mSidePads[side] == now.pad
            ? now.shuffle.Advance(dt, RandomCaptainChoices(scene, side)) : CaptainShuffle::Frame{-1, -1, false, false};
        if (scene->mSidePads[side] != now.pad || (!frame.finished && !now.shuffle.Running()))
        {
            // Its player's controller is gone, or no captain is left.
            now.shuffle.Stop();
            Light(scene, side, -1);
            if (scene->mSidePads[side] == now.pad) SetButton(scene, side, "off");
            continue;
        }
        Light(scene, side, frame.lit);
        if (frame.jumped) FEAudio::PlayAnimAudioEvent(kPortraitSound + now.pad, 0, 0, true);
        if (frame.shown != now.shown)
        {
            now.shown = frame.shown;
            ShowCaptain(scene, side, frame.shown);
        }
        // The one a draft takes when its clock runs out.
        scene->mSelectedCaptains[side] = frame.finished ? frame.shown : now.shuffle.Result();
        if (frame.finished) scene->OnCaptainPointerPress(now.pad, (void*)(std::uintptr_t)frame.shown);
    }
}

bool RandomCaptainRuns(int side)
{
    return side >= 0 && side < kSides && sSides[side].shuffle.Running();
}

int RandomCaptainResult(int side)
{
    return side >= 0 && side < kSides ? sSides[side].shuffle.Result() : -1;
}
