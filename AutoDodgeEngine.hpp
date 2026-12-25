#pragma once

#include <vector>
#include <cmath>
#include <algorithm>

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    Vec2 operator+(const Vec2& o) const { return {x + o.x, y + o.y}; }
    Vec2 operator-(const Vec2& o) const { return {x - o.x, y - o.y}; }
    Vec2 operator*(float s) const { return {x * s, y * s}; }

    float LengthSq() const { return x * x + y * y; }
    float Length() const { return std::sqrt(LengthSq()); }

    Vec2 Normalized() const {
        float len = Length();
        return (len > 1e-5f) ? Vec2{x / len, y / len} : Vec2{0.0f, 0.0f};
    }
};

struct ThreatProjectile {
    float x = 0.0f;
    float y = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    float radius = 95.0f;
    float damage = 1000.0f;
    float maxRange = 1200.0f;
};

class ITileMap {
public:
    virtual ~ITileMap() = default;
    virtual bool IsWalkable(float worldX, float worldY) const = 0;
};

class AutoDodgeEngine {
public:
    Vec2 ComputeBestDodge(
        const Vec2& playerPos,
        float playerRadius,
        const std::vector<ThreatProjectile>& threats,
        const ITileMap& tileMap,
        float safetyMargin = 45.0f
    ) const {
        if (threats.empty()) return {0.0f, 0.0f};

        // Проверяем, грозит ли текущая позиция попаданием
        float currentDanger = EvaluateDanger(playerPos, playerRadius, threats, safetyMargin);
        if (currentDanger <= 0.01f) {
            return {0.0f, 0.0f}; // Угрозы нет, оставляем управление игроку
        }

        // Перебираем 16 направлений вокруг персонажа (шаг 22.5 градуса)
        const int numAngles = 16;
        const float stepDist = 180.0f; // Дистанция шага проверки (~0.6 тайла)
        Vec2 bestDir = {0.0f, 0.0f};
        float bestScore = -1e9f;

        for (int i = 0; i < numAngles; ++i) {
            float angle = (2.0f * 3.14159265f * i) / numAngles;
            Vec2 dir = {std::cos(angle), std::sin(angle)};
            Vec2 candidatePos = playerPos + dir * stepDist;

            // Проверяем проходимость точки и промежуточного шага (стены/вода)
            if (!tileMap.IsWalkable(candidatePos.x, candidatePos.y) ||
                !tileMap.IsWalkable(playerPos.x + dir.x * (stepDist * 0.5f),
                                    playerPos.y + dir.y * (stepDist * 0.5f))) {
                continue;
            }

            float danger = EvaluateDanger(candidatePos, playerRadius, threats, safetyMargin);
            float score = -danger;

            if (score > bestScore) {
                bestScore = score;
                bestDir = dir;
            }
        }

        return bestDir;
    }

private:
    float EvaluateDanger(
        const Vec2& pos,
        float playerRadius,
        const std::vector<ThreatProjectile>& threats,
        float safetyMargin
    ) const {
        float totalDanger = 0.0f;

        for (const auto& t : threats) {
            Vec2 projPos = {t.x, t.y};
            Vec2 vel = {t.vx, t.vy};
            float speed = vel.Length();
            float hitRadius = playerRadius + t.radius + safetyMargin;

            // Статичная или медленная область поражения (лужа Барли, ульта Спайка)
            if (speed < 10.0f) {
                float dist = (pos - projPos).Length();
                if (dist < hitRadius) {
                    totalDanger += (hitRadius - dist) * (t.damage / 100.0f);
                }
                continue;
            }

            // Проекция позиции игрока на луч траектории летящего снаряда
            Vec2 dir = vel * (1.0f / speed);
            Vec2 toPlayer = pos - projPos;
            float along = toPlayer.x * dir.x + toPlayer.y * dir.y;

            // Снаряд уже пролетел мимо или не долетит до этой точки
            if (along < -t.radius || along > t.maxRange) {
                continue;
            }

            float clampedAlong = std::max(0.0f, std::min(along, t.maxRange));
            Vec2 closestPoint = projPos + dir * clampedAlong;
            float perpDist = (pos - closestPoint).Length();

            if (perpDist < hitRadius) {
                float timeToImpact = clampedAlong / speed;
                float urgency = 1.0f / (timeToImpact + 0.05f);
                totalDanger += (hitRadius - perpDist) * urgency * (t.damage / 500.0f);
            }
        }

        return totalDanger;
    }
};
