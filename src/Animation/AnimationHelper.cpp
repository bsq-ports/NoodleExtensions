#include <functional>
#include "GlobalNamespace/BeatmapCallbacksController.hpp"
#include "GlobalNamespace/BeatmapObjectSpawnController.hpp"
#include "GlobalNamespace/StaticBeatmapObjectSpawnMovementData.hpp"
#include "GlobalNamespace/BeatmapObjectSpawnMovementData.hpp"
#include "custom-json-data/shared/CustomBeatmapData.h"
#include "tracks/shared/Animation/PointDefinition.h"
#include "Animation/AnimationHelper.h"
#include "AssociatedData.h"
#include "NELogger.h"
#include "NECaches.h"


using namespace AnimationHelper;
using namespace GlobalNamespace;
using namespace NEVector;
using namespace CustomJSONData;
using namespace Animation;

// BeatmapObjectCallbackController.cpp
extern BeatmapCallbacksController* callbackController;

// Events.cpp
extern BeatmapObjectSpawnController* spawnController;

constexpr std::optional<Vector3> operator+(std::optional<Vector3> const& a, std::optional<Vector3> const& b) {
  if (a && b) {
    return *a + *b;
  }
  if (a) {
    return a;
  }

  if (b) {
    return b;
  }

  return std::nullopt;
}

template <typename T> constexpr std::optional<T> operator*(std::optional<T> const& a, std::optional<T> const& b) {
  if (a && b) {
    return *a * *b;
  }
  if (a) {
    return a;
  }
  if (b) {
    return b;
  }
  return std::nullopt;
}

/// `pointDefinition` interpolated at `time`, or nullopt if there is none.
template <typename T>
static std::optional<T> InterpolateOptional(std::optional<PointDefinitionW> const& pointDefinition, float time) {
  if (!pointDefinition) return std::nullopt;
  bool last;
  return pointDefinition->InterpolateAs<T>(time, last);
}

/// Path property `name` of every track at `time`, folded with `op`. Nullopt if no track has it.
template <typename T, typename Op>
static std::optional<T> CombinePathProperty(std::span<TrackW const> tracks, PropertyNames name, float time, Op op) {
  std::optional<T> result;
  for (auto const& track : tracks) {
    auto value = track.InterpolatePathProperty<T>(name, time);
    if (!value) continue;
    result = result ? op(*result, *value) : *value;
  }
  return result;
}

std::optional<NEVector::Vector3> AnimationHelper::GetDefinitePositionOffset(AnimationObjectData const& animationData,
                                                                            std::span<TrackW const> tracks,
                                                                            float time) {
  auto const& localDefinitePosition = animationData.definitePosition;

  std::optional<Vector3> pathDefinitePosition =
      InterpolateOptional<Vector3>(localDefinitePosition, time);

  // track animation only
  if (!pathDefinitePosition && !tracks.empty()) {
    pathDefinitePosition = CombinePathProperty<Vector3>(tracks, PropertyNames::DefinitePosition, time, std::plus<>());
  }

  if (!pathDefinitePosition) return std::nullopt;

  auto const& position = animationData.position;
  std::optional<Vector3> pathPosition = InterpolateOptional<Vector3>(position, time);

  std::optional<Vector3> positionOffset;

  if (!tracks.empty()) {
    bool const v2 = tracks.front().v2;

    // OffsetPosition is aliased to Position on v2 tracks
    auto const trackValues = TrackW::GetPropertiesValuesW(tracks);
    std::optional<Vector3> trackPosition = Animation::Combine(
        trackValues, v2 ? &PropertiesValuesW::position : &PropertiesValuesW::offsetPosition, std::plus<>());

    if (!pathPosition) {
      pathPosition = CombinePathProperty<Vector3>(tracks, PropertyNames::OffsetPosition, time, std::plus<>());
    }

    positionOffset = pathPosition + trackPosition;
  } else {
    positionOffset = pathPosition;
  }

  std::optional<Vector3> definitePosition = positionOffset + pathDefinitePosition;

  if (definitePosition) {
    definitePosition =
        definitePosition.value() * GlobalNamespace::StaticBeatmapObjectSpawnMovementData::kNoteLinesDistance;
  }

  if (NECaches::LeftHandedMode) {
    definitePosition = Animation::MirrorVectorNullable(definitePosition);
  }

  return definitePosition;
}

ObjectOffset AnimationHelper::GetObjectOffset(AnimationObjectData const& animationData, std::span<TrackW const> tracks,
                                              float time) {
  ObjectOffset offset;

  // Get path properties from animation data
  std::optional<Vector3> pathPosition = InterpolateOptional<Vector3>(animationData.position, time);
  std::optional<Quaternion> pathRotation = InterpolateOptional<Quaternion>(animationData.rotation, time);
  std::optional<Vector3> pathScale = InterpolateOptional<Vector3>(animationData.scale, time);
  std::optional<Quaternion> pathLocalRotation = InterpolateOptional<Quaternion>(animationData.localRotation, time);
  std::optional<float> pathDissolve = InterpolateOptional<float>(animationData.dissolve, time);
  std::optional<float> pathDissolveArrow = InterpolateOptional<float>(animationData.dissolveArrow, time);
  std::optional<float> pathCuttable = InterpolateOptional<float>(animationData.cuttable, time);

  if (!tracks.empty()) {
    bool const v2 = tracks.front().v2;

    // All path and value properties of every track, fetched in bulk
    auto const pathValues = TrackW::GetPathPropertiesValuesW(tracks, time);
    auto const trackValues = TrackW::GetPropertiesValuesW(tracks);

    auto const add = std::plus<>();
    auto const mul = TracksAD::simd::Multiplies();
    using Animation::Combine;

    // v2 tracks use position/rotation in place of offsetPosition/offsetWorldRotation
    if (!pathPosition) {
      pathPosition =
          Combine(pathValues, v2 ? &PathPropertiesValuesW::position : &PathPropertiesValuesW::offsetPosition, add);
    }
    if (!pathRotation) {
      pathRotation =
          Combine(pathValues, v2 ? &PathPropertiesValuesW::rotation : &PathPropertiesValuesW::offsetRotation, mul);
    }
    if (!pathScale) pathScale = Combine(pathValues, &PathPropertiesValuesW::scale, mul);
    if (!pathLocalRotation) pathLocalRotation = Combine(pathValues, &PathPropertiesValuesW::localRotation, mul);
    if (!pathDissolve) pathDissolve = Combine(pathValues, &PathPropertiesValuesW::dissolve, mul);
    if (!pathDissolveArrow) pathDissolveArrow = Combine(pathValues, &PathPropertiesValuesW::dissolveArrow, mul);
    if (!pathCuttable) pathCuttable = Combine(pathValues, &PathPropertiesValuesW::cuttable, mul);

    // Combine with track properties
    offset.positionOffset =
        pathPosition +
        Combine(trackValues, v2 ? &PropertiesValuesW::position : &PropertiesValuesW::offsetPosition, add);
    // Track rotation applies before (outside) the object's own path rotation
    offset.rotationOffset =
        Combine(trackValues, v2 ? &PropertiesValuesW::rotation : &PropertiesValuesW::offsetRotation, mul) *
        pathRotation;
    offset.scaleOffset = pathScale * Combine(trackValues, &PropertiesValuesW::scale, mul);
    offset.localRotationOffset = Combine(trackValues, &PropertiesValuesW::localRotation, mul) * pathLocalRotation;
    offset.dissolve = pathDissolve * Combine(trackValues, &PropertiesValuesW::dissolve, mul);
    offset.dissolveArrow = pathDissolveArrow * Combine(trackValues, &PropertiesValuesW::dissolveArrow, mul);
    offset.cuttable = pathCuttable * Combine(trackValues, &PropertiesValuesW::cuttable, mul);
  } else {
    // No tracks - use animation data only
    offset.positionOffset = pathPosition;
    offset.rotationOffset = pathRotation;
    offset.scaleOffset = pathScale;
    offset.localRotationOffset = pathLocalRotation;
    offset.dissolve = pathDissolve;
    offset.dissolveArrow = pathDissolveArrow;
    offset.cuttable = pathCuttable;
  }

  // Apply scale and mirroring
  if (offset.positionOffset)
    offset.positionOffset = offset.positionOffset.value() * StaticBeatmapObjectSpawnMovementData::kNoteLinesDistance;

  if (NECaches::LeftHandedMode) {
    offset.rotationOffset = Animation::MirrorQuaternionNullable(offset.rotationOffset);
    offset.localRotationOffset = Animation::MirrorQuaternionNullable(offset.localRotationOffset);
    offset.positionOffset = Animation::MirrorVectorNullable(offset.positionOffset);
    offset.scaleOffset = Animation::MirrorVectorNullable(offset.scaleOffset);
  }

  return offset;
}
