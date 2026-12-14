#pragma once
#include "RpgGame.h"
#include "RenderEffects.h"
#include "CharacterAnimation.h"
#include "WorldResources.h"
#include "OpenGL.h"
#include <array>
#include <filesystem>
#include <string>

class Renderer
{
  public:
    Renderer(int width, int height);
    ~Renderer();
    Renderer(const Renderer &) = delete;
    Renderer &operator=(const Renderer &) = delete;
    void Resize(int width, int height);
    void SetFrameRate(float framesPerSecond);
    void Draw(const RpgGame &game, int mouseX, int mouseY);
    WorldPoint Pick(int x, int y) const;
    bool IsUi(int x, int y, const RpgGame &game) const;
    void Shutdown();
    void Zoom(int direction);

  private:
    int width = 1280, height = 800;
    GLdouble model[16]{}, projection[16]{};
    GLint viewport[4]{};
    bool cameraReady = false, shadowPass = false;
    float zoom = 9;
    float framesPerSecond = 0;
    RenderEffects effects;
    WorldResources resources;
    std::array<CharacterAnimation, 8> characters;
    std::array<GLuint, 8> characterTextures{};
    std::array<GLuint, 3> portraits{};
    std::array<float, 3> portraitAspects{{1, 1, 1}};
    void Camera(const RpgGame &game);
    void Environment(const RpgGame &game);
    int ViewRadius() const;
    void Actors(const RpgGame &game);
    void ContactShadows(const RpgGame &game);
    void StoryHud(const RpgGame &game);
    void Hud(const RpgGame &game);
    void Minimap(const RpgGame &game);
    void TownBuildings(const RpgGame &game);
    void TownHud(const RpgGame &game);
    void WorldHud(const RpgGame &game);
    void DollActors(const DollBehaviorPrototype &training);
    void DollHud(const DollBehaviorPrototype &training, bool paused);
    bool Character(int index,
                   const std::string &clip,
                   float time,
                   float x,
                   float y,
                   float z,
                   bool mirror = false,
                   bool loop = true);
    void Sprite(float x,
                float y,
                float z,
                int kind,
                int frame,
                GLuint texture = 0,
                float aspect = .8f,
                bool mirror = false,
                float alpha = 1.0f);
    void Cube(float x, float y, float z, float sx, float sy, float sz, float r, float g, float b);
    void Line(float ax,
              float ay,
              float az,
              float bx,
              float by,
              float bz,
              float r,
              float g,
              float b,
              float alpha = 1);
    void Ring(float x, float y, float z, float radius, float r, float g, float b, float alpha = 1);
    void Telegraph(WorldPoint origin,
                   WorldPoint target,
                   float range,
                   float halfWidth,
                   float progress,
                   bool heavy);
    void Panel(float x, float y, float w, float h, float r, float g, float b, float alpha = 1);
    void Text(float x,
              float y,
              const std::string &text,
              float size = 14,
              float r = .85f,
              float g = .89f,
              float b = .9f);
    GLuint LoadPng(const std::filesystem::path &path, float &aspect);
};
