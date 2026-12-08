#pragma once
// Synthesised sound effects (no asset files needed). Each effect has its own
// waveOut voice, so effects can overlap and a new chomp never cuts off a death sound.
enum class Sfx { Start, ChompA, ChompB, EatGhost, EatFruit, Death, ExtraLife,
                Siren1, Siren2, Siren3, Siren4, Frightened, Eyes,  // looping background sounds
                Count };

namespace Audio {
void Init();
void Shutdown();
void Play(Sfx s);

// Looping background sound: Siren1..4 (faster as pellets run out), Frightened, Eyes.
// Pass Sfx::Count for silence. Call every frame; it only acts when the choice changes.
void SetAmbient(Sfx s);
void ToggleMute();
bool IsMuted();
}
