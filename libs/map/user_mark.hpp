#pragma once

#include "drape_frontend/user_marks_provider.hpp"

#include "indexer/feature_decl.hpp"

#include "geometry/latlon.hpp"
#include "geometry/point2d.hpp"

#include "base/macros.hpp"

#include <string>

class UserMark : public df::UserPointMark
{
public:
  enum class Priority : uint16_t
  {
    Default = 0,
    RouteStart,
    RouteFinish,
    RouteIntermediateC,
    RouteIntermediateB,
    RouteIntermediateA,
    TransitStop,
    TransitGate,
    TransitTransfer,
    TransitKeyStop,
    SpeedCamera,
    RoadWarning,
    RoadWarningFirstDirty,
    RoadWarningFirstToll,
    RoadWarningFirstFerry,
    RoadWarningFirstSteps,
    RoadWarningFirstGate,
    RoadWarningFirstLiftGate,
    RoadWarningFirstDifficultTrail,
    RoadWarningFirstExpertTrail,
  };

  enum Type : uint32_t
  {
    BOOKMARK,  // Should always be the first one
    API,
    SEARCH,
    STATIC,
    ROUTING,
    SPEED_CAM,
    ROAD_WARNING,
    TRANSIT,
    TRACK_INFO,
    TRACK_SELECTION,
    DEBUG_MARK,  // Plain "DEBUG" results in a name collision.
    COLORED,
    ROUTE_ALT,    // ETA balloon attached to a route variant (active or alternative).
    TRACK_ROUTE,  // Display-only checkpoints of the followed track.
    CUSTOM_PIN,   // Non-persistent custom pins displayed independently of active routing.
    CUSTOM_LINE,  // Non-persistent custom polylines displayed independently of active routing.
    USER_MARK_TYPES_COUNT,
    USER_MARK_TYPES_COUNT_MAX = 1000,
  };
  static_assert(BOOKMARK == 0);

  UserMark(kml::MarkId id, m2::PointD const & ptOrg, UserMark::Type type);
  UserMark(m2::PointD const & ptOrg, UserMark::Type type);

  static Type GetMarkType(kml::MarkId id);

  Type GetMarkType() const { return GetMarkType(GetId()); }
  kml::MarkGroupId GetGroupId() const override { return GetMarkType(); }

  // df::UserPointMark overrides.
  bool IsDirty() const override { return m_isDirty; }
  void ResetChanges() const override { m_isDirty = false; }
  bool IsVisible() const override { return true; }
  m2::PointD const & GetPivot() const override;
  m2::PointD GetPixelOffset() const override { return {0.0, 0.0}; }
  dp::Anchor GetAnchor() const override { return dp::Center; }
  bool GetDepthTestEnabled() const override { return true; }
  float GetDepth() const override { return kInvalidDepth; }
  df::DepthLayer GetDepthLayer() const override { return df::DepthLayer::UserMarkLayer; }
  drape_ptr<TitlesInfo> GetTitleDecl() const override { return nullptr; }
  drape_ptr<ColoredSymbolZoomInfo> GetColoredSymbols() const override { return nullptr; }
  drape_ptr<SymbolSizes> GetSymbolSizes() const override { return nullptr; }
  drape_ptr<SymbolOffsets> GetSymbolOffsets() const override { return nullptr; }
  uint16_t GetPriority() const override { return static_cast<uint16_t>(Priority::Default); }
  df::SpecialDisplacement GetDisplacement() const override { return df::SpecialDisplacement::UserMark; }
  uint32_t GetIndex() const override { return 0; }
  bool SymbolIsPOI() const override { return false; }
  bool HasTitlePriority() const override { return false; }
  int GetMinZoom() const override { return 1; }
  int GetMinTitleZoom() const override { return GetMinZoom(); }
  FeatureID GetFeatureID() const override { return FeatureID(); }
  df::ColorConstant GetColorConstant() const override { return {}; }
  bool IsMarkAboveText() const override { return false; }
  float GetSymbolOpacity() const override { return 1.0f; }
  bool IsSymbolSelectable() const override { return false; }

  ms::LatLon GetLatLon() const;

  virtual bool IsAvailableForSearch() const { return true; }

protected:
  void SetDirty() { m_isDirty = true; }

  m2::PointD m_ptOrg;

private:
  mutable bool m_isDirty = true;

  DISALLOW_COPY_AND_MOVE(UserMark);
};

class StaticMarkPoint : public UserMark
{
public:
  explicit StaticMarkPoint(m2::PointD const & ptOrg);

  drape_ptr<SymbolNameZoomInfo> GetSymbolNames() const override { return nullptr; }

  void SetPtOrg(m2::PointD const & ptOrg);
};

class MyPositionMarkPoint : public StaticMarkPoint
{
public:
  explicit MyPositionMarkPoint(m2::PointD const & ptOrg);

  void SetUserPosition(m2::PointD const & pt, bool hasPosition)
  {
    SetPtOrg(pt);
    m_hasPosition = hasPosition;
  }
  bool HasPosition() const { return m_hasPosition; }

private:
  bool m_hasPosition = false;
};

class DebugMarkPoint : public UserMark
{
public:
  explicit DebugMarkPoint(m2::PointD const & ptOrg);

  drape_ptr<SymbolNameZoomInfo> GetSymbolNames() const override;
};

class ColoredMarkPoint : public UserMark
{
public:
  explicit ColoredMarkPoint(m2::PointD const & ptOrg);

  void SetColor(dp::Color const & color);
  void SetRadius(float radius);
  bool SymbolIsPOI() const override { return true; }
  drape_ptr<SymbolNameZoomInfo> GetSymbolNames() const override { return nullptr; }
  drape_ptr<ColoredSymbolZoomInfo> GetColoredSymbols() const override;

private:
  ColoredSymbolZoomInfo m_coloredSymbols;
};

class CustomPinMark : public UserMark
{
public:
  enum class Style : uint8_t
  {
    Circle = 0,
    Start = 1,
    Finish = 2,
  };

  explicit CustomPinMark(m2::PointD const & ptOrg);

  void SetStyle(Style style);
  void SetTitle(std::string title, std::string subtitle);
  void SetBadgeText(std::string badgeText);
  void SetColors(dp::Color fillColor, dp::Color outlineColor, dp::Color badgeTextColor);
  void SetIndex(uint32_t index);

  dp::Anchor GetAnchor() const override;
  df::DepthLayer GetDepthLayer() const override { return df::DepthLayer::RoutingBottomMarkLayer; }
  uint16_t GetPriority() const override;
  uint32_t GetIndex() const override { return m_index; }
  bool HasTitlePriority() const override { return true; }
  df::SpecialDisplacement GetDisplacement() const override { return df::SpecialDisplacement::SpecialModeUserMark; }
  bool IsAvailableForSearch() const override { return false; }
  drape_ptr<TitlesInfo> GetTitleDecl() const override;
  drape_ptr<SymbolNameZoomInfo> GetSymbolNames() const override;
  drape_ptr<ColoredSymbolZoomInfo> GetColoredSymbols() const override;

private:
  Style m_style = Style::Circle;
  std::string m_badgeText;
  dp::TitleDecl m_titleDecl;
  dp::Color m_fillColor = dp::Color::FromARGB(0xFF1E88E5);
  dp::Color m_outlineColor = dp::Color::White();
  dp::Color m_badgeTextColor = dp::Color::White();
  uint32_t m_index = 0;
};

std::string DebugPrint(UserMark::Type type);
