#include "map/user_mark.hpp"
#include "map/user_mark_id_storage.hpp"

#include "drape_frontend/color_constants.hpp"
#include "drape_frontend/visual_params.hpp"

#include "geometry/mercator.hpp"

#include <utility>

namespace
{
df::ColorConstant constexpr kCustomPinPrimaryText = "RouteMarkPrimaryText";
df::ColorConstant constexpr kCustomPinPrimaryTextOutline = "RouteMarkPrimaryTextOutline";
df::ColorConstant constexpr kCustomPinSecondaryText = "RouteMarkSecondaryText";
df::ColorConstant constexpr kCustomPinSecondaryTextOutline = "RouteMarkSecondaryTextOutline";

float constexpr kCustomPinPrimaryTextSize = 10.5f;
float constexpr kCustomPinSecondaryTextSize = 10.0f;
float constexpr kCustomPinSecondaryOffsetY = 2.0f;
float constexpr kCustomPinBadgeTextSize = 12.0f;
float constexpr kCustomPinCircleRadius = 11.0f;
float constexpr kCustomPinOutlineWidth = 2.0f;
}  // namespace

UserMark::UserMark(kml::MarkId id, m2::PointD const & ptOrg, UserMark::Type type)
  : df::UserPointMark(id == kml::kInvalidMarkId ? UserMarkIdStorage::Instance().GetNextUserMarkId(type) : id)
  , m_ptOrg(ptOrg)
{
  ASSERT_EQUAL(GetMarkType(), type, ());
}

UserMark::UserMark(m2::PointD const & ptOrg, UserMark::Type type)
  : df::UserPointMark(UserMarkIdStorage::Instance().GetNextUserMarkId(type))
  , m_ptOrg(ptOrg)
{}

// static
UserMark::Type UserMark::GetMarkType(kml::MarkId id)
{
  return UserMarkIdStorage::GetMarkType(id);
}

m2::PointD const & UserMark::GetPivot() const
{
  return m_ptOrg;
}

ms::LatLon UserMark::GetLatLon() const
{
  return mercator::ToLatLon(m_ptOrg);
}

StaticMarkPoint::StaticMarkPoint(m2::PointD const & ptOrg) : UserMark(ptOrg, UserMark::Type::STATIC) {}

void StaticMarkPoint::SetPtOrg(m2::PointD const & ptOrg)
{
  SetDirty();
  m_ptOrg = ptOrg;
}

MyPositionMarkPoint::MyPositionMarkPoint(m2::PointD const & ptOrg) : StaticMarkPoint(ptOrg) {}

DebugMarkPoint::DebugMarkPoint(m2::PointD const & ptOrg) : UserMark(ptOrg, UserMark::Type::DEBUG_MARK) {}

drape_ptr<df::UserPointMark::SymbolNameZoomInfo> DebugMarkPoint::GetSymbolNames() const
{
  auto symbol = make_unique_dp<SymbolNameZoomInfo>();
  symbol->insert(std::make_pair(1 /* zoomLevel */, "search-result-non-found"));
  return symbol;
}

ColoredMarkPoint::ColoredMarkPoint(m2::PointD const & ptOrg) : UserMark(ptOrg, UserMark::Type::COLORED)
{
  auto const vs = static_cast<float>(df::VisualParams::Instance().GetVisualScale());

  df::ColoredSymbolViewParams params;
  params.m_outlineColor = dp::Color::White();
  params.m_outlineWidth = 1.5f * vs;
  params.m_radiusInPixels = 7.0f * vs;
  params.m_color = dp::Color::Green();
  m_coloredSymbols.m_needOverlay = false;
  m_coloredSymbols.m_zoomInfo.insert(std::make_pair(1, params));
}

void ColoredMarkPoint::SetColor(dp::Color const & color)
{
  SetDirty();
  m_coloredSymbols.m_zoomInfo.begin()->second.m_color = color;
}

void ColoredMarkPoint::SetRadius(float radius)
{
  SetDirty();

  auto const vs = static_cast<float>(df::VisualParams::Instance().GetVisualScale());
  m_coloredSymbols.m_zoomInfo.begin()->second.m_radiusInPixels = radius * vs;
}

drape_ptr<df::UserPointMark::ColoredSymbolZoomInfo> ColoredMarkPoint::GetColoredSymbols() const
{
  return make_unique_dp<ColoredSymbolZoomInfo>(m_coloredSymbols);
}

CustomPinMark::CustomPinMark(m2::PointD const & ptOrg) : UserMark(ptOrg, UserMark::Type::CUSTOM_PIN)
{
  m_titleDecl.m_anchor = dp::Top;
  m_titleDecl.m_primaryOptional = true;
  m_titleDecl.m_primaryTextFont.m_color = df::GetColorConstant(kCustomPinPrimaryText);
  m_titleDecl.m_primaryTextFont.m_outlineColor = df::GetColorConstant(kCustomPinPrimaryTextOutline);
  m_titleDecl.m_primaryTextFont.m_size = kCustomPinPrimaryTextSize;
  m_titleDecl.m_secondaryTextFont.m_color = df::GetColorConstant(kCustomPinSecondaryText);
  m_titleDecl.m_secondaryTextFont.m_outlineColor = df::GetColorConstant(kCustomPinSecondaryTextOutline);
  m_titleDecl.m_secondaryTextFont.m_size = kCustomPinSecondaryTextSize;
  m_titleDecl.m_secondaryOffset = m2::PointF(0, kCustomPinSecondaryOffsetY);
}

void CustomPinMark::SetStyle(Style style)
{
  SetDirty();
  m_style = style;
}

void CustomPinMark::SetTitle(std::string title, std::string subtitle)
{
  SetDirty();
  m_titleDecl.m_primaryText = std::move(title);
  if (!m_titleDecl.m_primaryText.empty())
  {
    m_titleDecl.m_secondaryText = std::move(subtitle);
    m_titleDecl.m_secondaryOptional = true;
  }
  else
  {
    m_titleDecl.m_secondaryText.clear();
  }
}

void CustomPinMark::SetBadgeText(std::string badgeText)
{
  SetDirty();
  m_badgeText = std::move(badgeText);
}

void CustomPinMark::SetColors(dp::Color fillColor, dp::Color outlineColor, dp::Color badgeTextColor)
{
  SetDirty();
  m_fillColor = fillColor;
  m_outlineColor = outlineColor;
  m_badgeTextColor = badgeTextColor;
}

void CustomPinMark::SetIndex(uint32_t index)
{
  SetDirty();
  m_index = index;
}

dp::Anchor CustomPinMark::GetAnchor() const
{
  return m_style == Style::Finish ? dp::Bottom : dp::Center;
}

uint16_t CustomPinMark::GetPriority() const
{
  switch (m_style)
  {
  case Style::Start: return static_cast<uint16_t>(Priority::RouteStart);
  case Style::Finish: return static_cast<uint16_t>(Priority::RouteFinish);
  case Style::Circle: return static_cast<uint16_t>(Priority::RouteIntermediateA);
  }
  UNREACHABLE();
}

drape_ptr<df::UserPointMark::TitlesInfo> CustomPinMark::GetTitleDecl() const
{
  auto titles = make_unique_dp<TitlesInfo>();
  if (m_style == Style::Circle && !m_badgeText.empty())
  {
    dp::TitleDecl badgeDecl;
    badgeDecl.m_primaryText = m_badgeText;
    badgeDecl.m_primaryTextFont.m_color = m_badgeTextColor;
    badgeDecl.m_primaryTextFont.m_size = kCustomPinBadgeTextSize;
    badgeDecl.m_anchor = dp::Center;
    badgeDecl.m_forceNoWrap = true;
    titles->push_back(std::move(badgeDecl));
  }

  if (!m_titleDecl.m_primaryText.empty())
    titles->push_back(m_titleDecl);

  return titles->empty() ? nullptr : std::move(titles);
}

drape_ptr<df::UserPointMark::SymbolNameZoomInfo> CustomPinMark::GetSymbolNames() const
{
  std::string name;
  switch (m_style)
  {
  case Style::Start: name = "route-point-start"; break;
  case Style::Finish: name = "route-point-finish"; break;
  case Style::Circle: return nullptr;
  }
  auto symbol = make_unique_dp<SymbolNameZoomInfo>();
  symbol->insert(std::make_pair(1 /* zoomLevel */, std::move(name)));
  return symbol;
}

drape_ptr<df::UserPointMark::ColoredSymbolZoomInfo> CustomPinMark::GetColoredSymbols() const
{
  if (m_style != Style::Circle)
    return nullptr;

  auto const vs = static_cast<float>(df::VisualParams::Instance().GetVisualScale());
  df::ColoredSymbolViewParams params;
  params.m_color = m_fillColor;
  params.m_shape = df::ColoredSymbolViewParams::Shape::Circle;
  params.m_radiusInPixels = kCustomPinCircleRadius * vs;
  params.m_outlineColor = m_outlineColor;
  params.m_outlineWidth = kCustomPinOutlineWidth * vs;

  auto coloredSymbol = make_unique_dp<ColoredSymbolZoomInfo>();
  coloredSymbol->m_zoomInfo[1] = params;
  return coloredSymbol;
}

std::string DebugPrint(UserMark::Type type)
{
  switch (type)
  {
  case UserMark::Type::API: return "API";
  case UserMark::Type::SEARCH: return "SEARCH";
  case UserMark::Type::STATIC: return "STATIC";
  case UserMark::Type::BOOKMARK: return "BOOKMARK";
  case UserMark::Type::DEBUG_MARK: return "DEBUG_MARK";
  case UserMark::Type::ROUTING: return "ROUTING";
  case UserMark::Type::ROAD_WARNING: return "ROAD_WARNING";
  case UserMark::Type::SPEED_CAM: return "SPEED_CAM";
  case UserMark::Type::TRANSIT: return "TRANSIT";
  case UserMark::Type::TRACK_INFO: return "TRACK_INFO";
  case UserMark::Type::TRACK_SELECTION: return "TRACK_SELECTION";
  case UserMark::Type::COLORED: return "COLORED";
  case UserMark::Type::ROUTE_ALT: return "ROUTE_ALT";
  case UserMark::Type::TRACK_ROUTE: return "TRACK_ROUTE";
  case UserMark::Type::CUSTOM_PIN: return "CUSTOM_PIN";
  case UserMark::Type::CUSTOM_LINE: return "CUSTOM_LINE";
  case UserMark::Type::USER_MARK_TYPES_COUNT: return "USER_MARK_TYPES_COUNT";
  case UserMark::Type::USER_MARK_TYPES_COUNT_MAX: return "USER_MARK_TYPES_COUNT_MAX";
  }
  UNREACHABLE();
}
