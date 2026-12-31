#include "app/organicmaps/sdk/Framework.hpp"

#include "app/organicmaps/sdk/FrameworkJni.hpp"
#include "app/organicmaps/sdk/bookmarks/data/MapObject.hpp"
#include "app/organicmaps/sdk/core/jni_helper.hpp"
#include "app/organicmaps/sdk/opengl/androidoglcontextfactory.hpp"
#include "app/organicmaps/sdk/platform/AndroidPlatform.hpp"
#include "app/organicmaps/sdk/routing/RoutingJni.hpp"
#include "routing/distance_matrix.hpp"
#include "app/organicmaps/sdk/util/Distance.hpp"
#include "app/organicmaps/sdk/util/NetworkPolicy.hpp"
#include "app/organicmaps/sdk/vulkan/android_vulkan_context_factory.hpp"

#include "map/bookmark_helpers.hpp"
#include "map/framework.hpp"
#include "map/place_page_info.hpp"
#include "map/routing_mark.hpp"
#include "map/user_mark.hpp"
#include "map/user_mark_id_storage.hpp"

#include "storage/country_info_getter.hpp"
#include "storage/storage_defines.hpp"
#include "storage/storage_helpers.hpp"

#include "drape_frontend/user_event_stream.hpp"
#include "drape_frontend/visual_params.hpp"

#include "drape/pointers.hpp"
#include "drape/support_manager.hpp"

#include "coding/files_container.hpp"

#include "geometry/angles.hpp"
#include "geometry/distance_on_sphere.hpp"
#include "geometry/mercator.hpp"
#include "geometry/point_with_altitude.hpp"

#include "indexer/data_source.hpp"
#include "indexer/feature_altitude.hpp"
#include "indexer/feature_meta.hpp"
#include "indexer/validate_and_format_contacts.hpp"

#include "routing/following_info.hpp"
#include "routing/routing_options.hpp"
#include "routing/speed_camera_manager.hpp"

#include "platform/country_file.hpp"
#include "platform/local_country_file.hpp"
#include "platform/local_country_file_utils.hpp"
#include "platform/locale.hpp"
#include "platform/localization.hpp"
#include "platform/location.hpp"
#include "platform/measurement_utils.hpp"
#include "platform/network_policy.hpp"
#include "platform/platform.hpp"
#include "platform/preferred_languages.hpp"
#include "platform/settings.hpp"

#include "base/assert.hpp"
#include "base/file_name_utils.hpp"
#include "base/logging.hpp"
#include "base/math.hpp"
#include "base/sunrise_sunset.hpp"

#include "ge0/url_generator.hpp"

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <android/api-level.h>

CheckedPtr<android::Framework> g_framework;

namespace platform
{
NetworkPolicy ToNativeNetworkPolicy(JNIEnv * env, jobject obj)
{
  return NetworkPolicy(network_policy::GetNetworkPolicyStatus(env, obj));
}
}  // namespace platform

static_assert(sizeof(int) >= 4, "Size of jint is less than 4 bytes.");

::Framework * frm()
{
  return g_framework->NativeFramework();
}

namespace
{
jobject g_placePageActivationListener = nullptr;

RouteMarkData MakeRouteMarkData(JNIEnv * env, jstring title, jstring subtitle, RouteMarkType type,
                                jboolean isMyPosition, jdouble lat, jdouble lon)
{
  RouteMarkData data;
  data.m_title = jni::ToNativeString(env, title);
  data.m_subTitle = jni::ToNativeString(env, subtitle);
  data.m_pointType = type;
  data.m_isMyPosition = static_cast<bool>(isMyPosition);
  data.m_position = mercator::FromLatLon(lat, lon);

  return data;
}

android::AndroidVulkanContextFactory * CastFactory(drape_ptr<dp::GraphicsContextFactory> const & f)
{
  return dynamic_cast<android::AndroidVulkanContextFactory *>(f.get());
}
}  // namespace

namespace android
{

enum MultiTouchAction
{
  MULTITOUCH_UP = 0x00000001,
  MULTITOUCH_DOWN = 0x00000002,
  MULTITOUCH_MOVE = 0x00000003,
  MULTITOUCH_CANCEL = 0x00000004
};

Framework::Framework(std::function<void()> && afterMapsLoaded) : m_work({} /* params */, false /* loadMaps */)
{
  using namespace std::placeholders;

  m_work.LoadMapsAsync(std::move(afterMapsLoaded));

  m_work.GetTrafficManager().SetStateListener(std::bind(&Framework::TrafficStateChanged, this, _1));
  m_work.GetTransitManager().SetStateListener(std::bind(&Framework::TransitSchemeStateChanged, this, _1));
  m_work.GetIsolinesManager().SetStateListener(std::bind(&Framework::IsolinesSchemeStateChanged, this, _1));
  m_work.GetPowerManager().Subscribe(this);
}

void Framework::OnLocationError(int errorCode)
{
  m_work.OnLocationError(static_cast<location::TLocationError>(errorCode));
}

void Framework::OnLocationUpdated(location::GpsInfo const & info)
{
  m_work.OnLocationUpdate(info);
}

void Framework::OnCompassUpdated(location::CompassInfo const & info, bool forceRedraw)
{
  static double const COMPASS_THRESHOLD = math::DegToRad(1.0);

  /// @todo Do not emit compass bearing too often.
  /// Need to make more experiments in future.
  if (forceRedraw || fabs(ang::GetShortestDistance(m_lastCompass, info.m_bearing)) >= COMPASS_THRESHOLD)
  {
    m_lastCompass = info.m_bearing;
    m_work.OnCompassUpdate(info);
  }
}

void Framework::MyPositionModeChanged(location::EMyPositionMode mode, bool routingActive)
{
  if (m_myPositionModeSignal)
    m_myPositionModeSignal(mode, routingActive);
}

void Framework::TrafficStateChanged(TrafficManager::TrafficState state)
{
  if (m_onTrafficStateChangedFn)
    m_onTrafficStateChangedFn(state);
}

void Framework::TransitSchemeStateChanged(TransitReadManager::TransitSchemeState state)
{
  if (m_onTransitStateChangedFn)
    m_onTransitStateChangedFn(state);
}

void Framework::IsolinesSchemeStateChanged(IsolinesManager::IsolinesState state)
{
  if (m_onIsolinesStateChangedFn)
    m_onIsolinesStateChangedFn(state);
}

bool Framework::DestroySurfaceOnDetach()
{
  if (m_vulkanContextFactory)
    return false;
  return true;
}

bool Framework::CreateDrapeEngine(JNIEnv * env, jobject jSurface, int densityDpi, bool firstLaunch,
                                  bool launchByDeepLink, uint32_t appVersionCode, bool isCustomROM)
{
  // Vulkan is supported only since Android 8.0, because some Android devices with Android 7.x
  // have fatal driver issue, which can lead to process termination and whole OS destabilization.
  int constexpr kMinSdkVersionForVulkan = 26;
  int const sdkVersion = android_get_device_api_level();
  LOG(LINFO, ("Android SDK version in the Drape Engine:", sdkVersion));
  auto const vulkanForbidden =
      sdkVersion < kMinSdkVersionForVulkan || dp::SupportManager::Instance().IsVulkanForbidden();
  if (vulkanForbidden)
    LOG(LWARNING, ("Vulkan API is forbidden on this device."));

  m_vulkanContextFactory.reset();
  m_oglContextFactory.reset();
  ::Framework::DrapeCreationParams p;

  if (m_work.LoadPreferredGraphicsAPI() == dp::ApiVersion::Vulkan && !vulkanForbidden)
  {
    auto vkFactory = make_unique_dp<AndroidVulkanContextFactory>(appVersionCode, sdkVersion, isCustomROM);
    if (!vkFactory->IsVulkanSupported())
    {
      LOG(LWARNING, ("Vulkan API is not supported."));
    }
    else
    {
      vkFactory->SetSurface(env, jSurface);
      if (!vkFactory->IsValid())
      {
        LOG(LWARNING, ("Invalid Vulkan API context."));
      }
      else
      {
        p.m_apiVersion = dp::ApiVersion::Vulkan;
        p.m_surfaceWidth = vkFactory->GetWidth();
        p.m_surfaceHeight = vkFactory->GetHeight();

        m_vulkanContextFactory = std::move(vkFactory);
      }
    }
  }

  if (!m_vulkanContextFactory)
  {
    auto oglFactory = make_unique_dp<AndroidOGLContextFactory>(env, jSurface);
    if (!oglFactory->IsValid())
    {
      LOG(LWARNING, ("Invalid GL context."));
      return false;
    }
    p.m_apiVersion = dp::ApiVersion::OpenGLES3;
    p.m_surfaceWidth = oglFactory->GetWidth();
    p.m_surfaceHeight = oglFactory->GetHeight();

    m_oglContextFactory = make_unique_dp<dp::ThreadSafeFactory>(oglFactory.release());
  }

  p.m_visualScale = df::DPI2VS(densityDpi);
  // Only a cold start into the Api or Editor chooser reaches this, and both want the default viewport change.
  // Routing sets its mode when the engine already exists, so it always goes through SetChoosePositionMode().
  p.m_isChoosePositionMode = m_isChoosePositionMode != ChoosePositionMode::None;
  p.m_hints.m_isFirstLaunch = firstLaunch;
  p.m_hints.m_isLaunchByDeepLink = launchByDeepLink;
  ASSERT(!m_guiPositions.empty(), ("GUI elements must be set-up before engine is created"));
  p.m_widgetsInitInfo = m_guiPositions;

  m_work.SetMyPositionModeListener(
      std::bind(&Framework::MyPositionModeChanged, this, std::placeholders::_1, std::placeholders::_2));

  if (m_vulkanContextFactory)
    m_work.CreateDrapeEngine(make_ref(m_vulkanContextFactory), std::move(p));
  else
    m_work.CreateDrapeEngine(make_ref(m_oglContextFactory), std::move(p));
  m_work.EnterForeground();

  return true;
}

bool Framework::IsDrapeEngineCreated() const
{
  return m_work.IsDrapeEngineCreated();
}

void Framework::UpdateDpi(int dpi)
{
  m_work.UpdateVisualScale(df::DPI2VS(dpi));
}

void Framework::Resize(JNIEnv * env, jobject jSurface, int w, int h)
{
  if (m_vulkanContextFactory)
  {
    auto vulkanContextFactory = CastFactory(m_vulkanContextFactory);
    if (vulkanContextFactory->GetWidth() != w || vulkanContextFactory->GetHeight() != h)
    {
      m_vulkanContextFactory->SetPresentAvailable(false);
      m_work.SetRenderingDisabled(false /* destroySurface */);

      vulkanContextFactory->ChangeSurface(env, jSurface, w, h);

      vulkanContextFactory->SetPresentAvailable(true);
      m_work.SetRenderingEnabled();
    }
  }
  else
  {
    m_oglContextFactory->CastFactory<AndroidOGLContextFactory>()->UpdateSurfaceSize(w, h);
  }
  m_work.OnSize(w, h);
}

void Framework::DetachSurface(bool destroySurface)
{
  LOG(LINFO, ("Detach surface started. destroySurface =", destroySurface));
  if (m_vulkanContextFactory)
  {
    m_vulkanContextFactory->SetPresentAvailable(false);
  }
  else
  {
    ASSERT(m_oglContextFactory != nullptr, ());
    m_oglContextFactory->SetPresentAvailable(false);
  }

  if (destroySurface)
  {
    LOG(LINFO, ("Destroy surface."));
    m_isSurfaceDestroyed = true;
    m_work.OnDestroySurface();
  }

  if (m_vulkanContextFactory)
  {
    // With Vulkan we don't need to recreate all graphics resources,
    // we have to destroy only resources bound with surface (swapchains,
    // image views, framebuffers and command buffers). All these resources will be
    // destroyed in ResetSurface().
    m_work.SetRenderingDisabled(false /* destroySurface */);

    // Allow pipeline dump only on enter background.
    CastFactory(m_vulkanContextFactory)->ResetSurface(destroySurface /* allowPipelineDump */);
  }
  else
  {
    m_work.SetRenderingDisabled(destroySurface);
    auto factory = m_oglContextFactory->CastFactory<AndroidOGLContextFactory>();
    factory->ResetSurface();
  }
  LOG(LINFO, ("Detach surface finished."));
}

bool Framework::AttachSurface(JNIEnv * env, jobject jSurface)
{
  LOG(LINFO, ("Attach surface started."));

  int w = 0, h = 0;
  if (m_vulkanContextFactory)
  {
    auto factory = CastFactory(m_vulkanContextFactory);
    factory->SetSurface(env, jSurface);
    if (!factory->IsValid())
    {
      LOG(LWARNING, ("Invalid Vulkan API context."));
      return false;
    }
    w = factory->GetWidth();
    h = factory->GetHeight();
  }
  else
  {
    ASSERT(m_oglContextFactory != nullptr, ());
    auto factory = m_oglContextFactory->CastFactory<AndroidOGLContextFactory>();
    factory->SetSurface(env, jSurface);
    if (!factory->IsValid())
    {
      LOG(LWARNING, ("Invalid GL context."));
      return false;
    }
    w = factory->GetWidth();
    h = factory->GetHeight();
  }

  ASSERT(!m_guiPositions.empty(), ("GUI elements must be set-up before engine is created"));

  if (m_vulkanContextFactory)
  {
    m_vulkanContextFactory->SetPresentAvailable(true);
    m_work.SetRenderingEnabled();
  }
  else
  {
    m_oglContextFactory->SetPresentAvailable(true);
    m_work.SetRenderingEnabled(make_ref(m_oglContextFactory));
  }

  if (m_isSurfaceDestroyed)
  {
    LOG(LINFO, ("Recover surface, viewport size:", w, h));
    bool const recreateContextDependentResources = (m_vulkanContextFactory == nullptr);
    m_work.OnRecoverSurface(w, h, recreateContextDependentResources);
    m_isSurfaceDestroyed = false;
  }

  LOG(LINFO, ("Attach surface finished."));

  return true;
}

void Framework::PauseSurfaceRendering()
{
  if (m_vulkanContextFactory)
    m_vulkanContextFactory->SetPresentAvailable(false);
  if (m_oglContextFactory)
    m_oglContextFactory->SetPresentAvailable(false);

  LOG(LINFO, ("Pause surface rendering."));
}

void Framework::ResumeSurfaceRendering()
{
  if (m_vulkanContextFactory)
  {
    if (CastFactory(m_vulkanContextFactory)->IsValid())
      m_vulkanContextFactory->SetPresentAvailable(true);
  }
  if (m_oglContextFactory)
  {
    AndroidOGLContextFactory * factory = m_oglContextFactory->CastFactory<AndroidOGLContextFactory>();
    if (factory->IsValid())
      factory->SetPresentAvailable(true);
  }
  LOG(LINFO, ("Resume surface rendering."));
}

void Framework::SetMapStyle(MapStyle mapStyle)
{
  m_work.SetMapStyle(mapStyle);
}

void Framework::MarkMapStyle(MapStyle mapStyle)
{
  // In case of Vulkan rendering we don't recreate geometry and textures data, so
  // we need use SetMapStyle instead of MarkMapStyle in all cases.
  if (m_vulkanContextFactory)
    m_work.SetMapStyle(mapStyle);
  else
    m_work.MarkMapStyle(mapStyle);
}

MapStyle Framework::GetMapStyle() const
{
  return m_work.GetMapStyle();
}

void Framework::Save3dMode(bool allow3d, bool allow3dBuildings)
{
  m_work.Save3dMode(allow3d, allow3dBuildings);
}

void Framework::Set3dMode(bool allow3d, bool allow3dBuildings)
{
  m_work.Allow3dMode(allow3d, allow3dBuildings);
}

void Framework::Get3dMode(bool & allow3d, bool & allow3dBuildings)
{
  m_work.Load3dMode(allow3d, allow3dBuildings);
}

void Framework::SetMapLanguageCode(std::string const & languageCode)
{
  m_work.SetMapLanguageCode(languageCode);
}

std::string Framework::GetMapLanguageCode()
{
  return m_work.GetMapLanguageCode();
}

void Framework::SetChoosePositionMode(ChoosePositionMode mode, bool isBusiness, m2::PointD const * optionalPosition)
{
  m_isChoosePositionMode = mode;
  m_work.BlockTapEvents(mode != ChoosePositionMode::None);
  // A route point is picked from the view the user already has, so recentring and zooming in to the
  // add-place scale would throw away the very context they are choosing from.
  m_work.EnableChoosePositionMode(mode != ChoosePositionMode::None, isBusiness, optionalPosition,
                                  mode != ChoosePositionMode::Routing /* shouldChangeViewport */);
}

ChoosePositionMode Framework::GetChoosePositionMode()
{
  return m_isChoosePositionMode;
}

storage::Storage & Framework::GetStorage()
{
  return m_work.GetStorage();
}

DataSource const & Framework::GetDataSource()
{
  return m_work.GetDataSource();
}

void Framework::ShowNode(storage::CountryId const & idx, bool zoomToDownloadButton)
{
  if (zoomToDownloadButton)
  {
    m2::RectD const rect = CalcLimitRect(idx, m_work.GetStorage(), m_work.GetCountryInfoGetter());
    m_work.SetViewportCenter(rect.Center(), 10);
  }
  else
  {
    m_work.ShowNode(idx);
  }
}

void Framework::Scale(double factor, m2::PointD const & pxPoint, bool isAnim)
{
  m_work.Scale(factor, pxPoint, isAnim);
}

void Framework::Scroll(double distanceX, double distanceY)
{
  m_work.Scroll(distanceX, distanceY);
}

void Framework::Touch(int action, Finger const & f1, Finger const & f2, uint8_t maskedPointer)
{
  MultiTouchAction eventType = static_cast<MultiTouchAction>(action);
  df::TouchEvent event;

  switch (eventType)
  {
  case MULTITOUCH_DOWN: event.SetTouchType(df::TouchEvent::TOUCH_DOWN); break;
  case MULTITOUCH_MOVE: event.SetTouchType(df::TouchEvent::TOUCH_MOVE); break;
  case MULTITOUCH_UP: event.SetTouchType(df::TouchEvent::TOUCH_UP); break;
  case MULTITOUCH_CANCEL: event.SetTouchType(df::TouchEvent::TOUCH_CANCEL); break;
  default: return;
  }

  df::Touch touch;
  touch.m_location = m2::PointD(f1.m_x, f1.m_y);
  touch.m_id = f1.m_id;
  event.SetFirstTouch(touch);

  touch.m_location = m2::PointD(f2.m_x, f2.m_y);
  touch.m_id = f2.m_id;
  event.SetSecondTouch(touch);

  event.SetFirstMaskedPointer(maskedPointer);
  m_work.TouchEvent(event);
}

void Framework::AddString(std::string const & name, std::string const & value)
{
  m_work.AddString(name, value);
}

void Framework::Scale(::Framework::EScaleMode mode)
{
  m_work.Scale(mode, true);
}

void Framework::Scale(m2::PointD const & centerPt, int targetZoom, bool animate)
{
  ref_ptr<df::DrapeEngine> engine = m_work.GetDrapeEngine();
  if (engine)
    engine->SetModelViewCenter(centerPt, targetZoom, animate, false);
}

::Framework * Framework::NativeFramework()
{
  return &m_work;
}

void Framework::AddLocalMaps()
{
  m_work.RegisterAllMaps();
  m_work.GetSearchAPI().InitAfterWorldLoaded();
}

void Framework::RemoveLocalMaps()
{
  m_work.DeregisterAllMaps();
}

void Framework::ReloadWorldMaps()
{
  /// @todo Can invent more optimal routine to remove/add World files only.
  RemoveLocalMaps();
  AddLocalMaps();
}

void Framework::ReplaceBookmark(kml::MarkId markId, kml::BookmarkData & bm)
{
  m_work.GetBookmarkManager().GetEditSession().UpdateBookmark(markId, bm);
}

void Framework::ChangeTrackColor(kml::TrackId trackId, dp::Color color)
{
  m_work.GetBookmarkManager().GetEditSession().ChangeTrackColor(trackId, color);
}

void Framework::MoveBookmark(kml::MarkId markId, kml::MarkGroupId curCat, kml::MarkGroupId newCat)
{
  m_work.GetBookmarkManager().GetEditSession().MoveBookmark(markId, curCat, newCat);
}

void Framework::MoveTrack(kml::TrackId trackId, kml::MarkGroupId curCat, kml::MarkGroupId newCat)
{
  m_work.GetBookmarkManager().GetEditSession().MoveTrack(trackId, curCat, newCat);
}

void Framework::ExecuteMapApiRequest()
{
  return m_work.ExecuteMapApiRequest();
}

bool Framework::DeactivatePopup()
{
  return m_work.DeactivateMapSelection();
}

void Framework::DeactivateMapSelectionCircle(bool restoreViewport)
{
  m_work.DeactivateMapSelectionCircle(restoreViewport);
}

/*
string Framework::GetOutdatedCountriesString()
{
  vector<Country const *> countries;
  class Storage const & storage = GetStorage();
  storage.GetOutdatedCountries(countries);

  string res;
  NodeAttrs attrs;

  for (size_t i = 0; i < countries.size(); ++i)
  {
    storage.GetNodeAttrs(countries[i]->Name(), attrs);

    if (i > 0)
      res += ", ";

    res += attrs.m_nodeLocalName;
  }

  return res;
}
*/

void Framework::SetTrafficStateListener(TrafficManager::TrafficStateChangedFn const & fn)
{
  m_onTrafficStateChangedFn = fn;
}

void Framework::SetTransitSchemeListener(TransitReadManager::TransitStateChangedFn const & function)
{
  m_onTransitStateChangedFn = function;
}

void Framework::SetIsolinesListener(IsolinesManager::IsolinesStateChangedFn const & function)
{
  m_onIsolinesStateChangedFn = function;
}

bool Framework::IsTrafficEnabled()
{
  return m_work.GetTrafficManager().IsEnabled();
}

void Framework::EnableTraffic()
{
  m_work.GetTrafficManager().SetEnabled(true);
  NativeFramework()->SaveTrafficEnabled(true);
}

void Framework::DisableTraffic()
{
  m_work.GetTrafficManager().SetEnabled(false);
  NativeFramework()->SaveTrafficEnabled(false);
}

void Framework::SetMyPositionModeListener(location::TMyPositionModeChanged const & fn)
{
  m_myPositionModeSignal = fn;
}

location::EMyPositionMode Framework::GetMyPositionMode() const
{
  // No need in assertion here, return location::PendingPosition if no engine created.
  // ASSERT(IsDrapeEngineCreated(), ());

  return m_work.GetMyPositionMode();
}

void Framework::SwitchMyPositionNextMode()
{
  ASSERT(IsDrapeEngineCreated(), ());
  m_work.SwitchMyPositionNextMode();
}

void Framework::SetupWidget(gui::EWidget widget, float x, float y, dp::Anchor anchor)
{
  m_guiPositions[widget] = gui::Position(m2::PointF(x, y), anchor);
}

void Framework::UpdateMyPositionRoutingOffset(int offsetY)
{
  NativeFramework()->UpdateMyPositionRoutingOffset(false, offsetY);
}

void Framework::ApplyWidgets()
{
  gui::TWidgetsLayoutInfo layout;
  for (auto const & widget : m_guiPositions)
    layout[widget.first] = widget.second.m_pixelPivot;

  m_work.SetWidgetLayout(std::move(layout));
}

void Framework::CleanWidgets()
{
  m_guiPositions.clear();
}

void Framework::SetupMeasurementSystem()
{
  m_work.SetupMeasurementSystem();
}

place_page::Info & Framework::GetPlacePageInfo()
{
  return m_work.GetCurrentPlacePageInfo();
}

bool Framework::IsAutoRetryDownloadFailed()
{
  return m_work.GetDownloadingPolicy().IsAutoRetryDownloadFailed();
}

bool Framework::IsDownloadOn3gEnabled()
{
  return m_work.GetDownloadingPolicy().IsCellularDownloadEnabled();
}

void Framework::EnableDownloadOn3g()
{
  m_work.GetDownloadingPolicy().EnableCellularDownload(true);
}

/*
int Framework::ToDoAfterUpdate() const
{
  return (int) m_work.ToDoAfterUpdate();
}
*/

void Framework::OnPowerFacilityChanged(power_management::Facility const facility, bool enabled)
{
  // Dummy
  // TODO: provide information for UI Properties.
}

void Framework::OnPowerSchemeChanged(power_management::Scheme const actualScheme)
{
  // Dummy
  // TODO: provide information for UI Properties.
}
}  // namespace android

//============ GLUE CODE for app.organicmaps.Framework class =============//
/*            ____
 *          _ |||| _
 *          \\    //
 *           \\  //
 *            \\//
 *             \/
 */

extern "C"
{
void CallRoutingListener(std::shared_ptr<jobject> listener, int errorCode, storage::CountriesSet const & absentMaps)
{
  JNIEnv * env = jni::GetEnv();
  jmethodID const method = jni::GetMethodID(env, *listener, "onRoutingEvent", "(I[Ljava/lang/String;)V");
  ASSERT(method, ());

  env->CallVoidMethod(*listener, method, errorCode,
                      jni::TScopedLocalObjectArrayRef(env, jni::ToJavaStringArray(env, absentMaps)).get());
}

void CallRouteProgressListener(std::shared_ptr<jobject> listener, float progress)
{
  JNIEnv * env = jni::GetEnv();
  jmethodID const methodId = jni::GetMethodID(env, *listener, "onRouteBuildingProgress", "(F)V");
  env->CallVoidMethod(*listener, methodId, progress);
}

void CallRouteRecommendationListener(std::shared_ptr<jobject> listener, RoutingManager::Recommendation recommendation)
{
  JNIEnv * env = jni::GetEnv();
  jmethodID const methodId =
      jni::GetMethodID(env, *listener, "onRecommend", "(Lapp/organicmaps/sdk/routing/RouteRecommendationType;)V");
  env->CallVoidMethod(*listener, methodId, routing_jni::GetRouteRecommendationType(env, recommendation));
}

void CallTrackEntryTapListener(std::shared_ptr<jobject> listener)
{
  JNIEnv * env = jni::GetEnv();
  env->CallVoidMethod(*listener, jni::GetMethodID(env, *listener, "run", "()V"));
}

/// @name JNI EXPORTS
JNIEXPORT jstring Java_app_organicmaps_sdk_Framework_nativeGetAddress(JNIEnv * env, jclass clazz, jdouble lat,
                                                                      jdouble lon)
{
  auto const info = frm()->GetAddressAtPoint(mercator::FromLatLon(lat, lon));
  return jni::ToJavaString(env, info.FormatAddress());
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeClearApiPoints(JNIEnv * env, jclass clazz)
{
  frm()->GetBookmarkManager().GetEditSession().ClearGroup(UserMark::Type::API);
}

JNIEXPORT jint Java_app_organicmaps_sdk_Framework_nativeParseAndSetApiUrl(JNIEnv * env, jclass clazz, jstring url)
{
  return static_cast<jint>(frm()->ParseAndSetApiURL(jni::ToNativeString(env, url)));
}

JNIEXPORT jobject Java_app_organicmaps_sdk_Framework_nativeGetParsedRoutingData(JNIEnv * env, jclass clazz)
{
  using namespace url_scheme;
  static jclass const pointClazz = jni::GetGlobalClassRef(env, "app/organicmaps/sdk/api/RoutePoint");
  // Java signature : RoutePoint(double lat, double lon, String name)
  static jmethodID const pointConstructor = jni::GetConstructorID(env, pointClazz, "(DDLjava/lang/String;)V");

  static jclass const routeDataClazz = jni::GetGlobalClassRef(env, "app/organicmaps/sdk/api/ParsedRoutingData");
  // Java signature : ParsedRoutingData(RoutePoint[] points, int routerType) {
  static jmethodID const routeDataConstructor =
      jni::GetConstructorID(env, routeDataClazz, "([Lapp/organicmaps/sdk/api/RoutePoint;I)V");

  auto const & routingData = frm()->GetParsedRoutingData();
  jobjectArray points =
      jni::ToJavaArray(env, pointClazz, routingData.m_points, [](JNIEnv * env, RoutePoint const & point)
  {
    jni::TScopedLocalRef const name(env, jni::ToJavaString(env, point.m_name));
    return env->NewObject(pointClazz, pointConstructor, mercator::YToLat(point.m_org.y),
                          mercator::XToLon(point.m_org.x), name.get());
  });

  return env->NewObject(routeDataClazz, routeDataConstructor, points, routingData.m_type);
}

JNIEXPORT jobject Java_app_organicmaps_sdk_Framework_nativeGetParsedSearchRequest(JNIEnv * env, jclass clazz)
{
  using namespace url_scheme;
  static jclass const cl = jni::GetGlobalClassRef(env, "app/organicmaps/sdk/api/ParsedSearchRequest");
  // Java signature : ParsedSearchRequest(String query, String locale, double lat, double lon, boolean isSearchOnMap)
  static jmethodID const ctor = jni::GetConstructorID(env, cl, "(Ljava/lang/String;Ljava/lang/String;DDZ)V");
  auto const & r = frm()->GetParsedSearchRequest();
  ms::LatLon const center = frm()->GetParsedCenterLatLon();
  return env->NewObject(cl, ctor, jni::ToJavaString(env, r.m_query), jni::ToJavaString(env, r.m_locale), center.m_lat,
                        center.m_lon, r.m_isSearchOnMap);
}

JNIEXPORT jstring Java_app_organicmaps_sdk_Framework_nativeGetParsedAppName(JNIEnv * env, jclass)
{
  std::string const & appName = frm()->GetParsedAppName();
  return (appName.empty()) ? nullptr : jni::ToJavaString(env, appName);
}

JNIEXPORT jstring Java_app_organicmaps_sdk_Framework_nativeGetParsedOAuth2Code(JNIEnv * env, jclass)
{
  std::string const & code = frm()->GetParsedOAuth2Code();
  return jni::ToJavaString(env, code);
}

// Custom raster background tiles (Settings -> Map tiles).
JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeSetBackgroundTiles(JNIEnv * env, jclass, jboolean enabled,
                                                                           jstring url, jint cacheSizeMB,
                                                                           jint areaOpacityPct)
{
  frm()->SetBackgroundTiles(static_cast<bool>(enabled), jni::ToNativeString(env, url),
                            static_cast<uint32_t>(cacheSizeMB), static_cast<uint32_t>(areaOpacityPct));
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeSetBackgroundTilesEnabled(JNIEnv *, jclass, jboolean enabled)
{
  frm()->SetBackgroundTilesEnabled(static_cast<bool>(enabled));
}

JNIEXPORT jstring Java_app_organicmaps_sdk_Framework_nativeGetBackgroundTilesUrl(JNIEnv * env, jclass)
{
  return jni::ToJavaString(env, frm()->GetBackgroundTilesURL());
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeIsWellFormedBackgroundTilesUrl(JNIEnv * env, jclass,
                                                                                           jstring url)
{
  return static_cast<jboolean>(Framework::IsWellFormedBackgroundTilesURL(jni::ToNativeString(env, url)));
}

JNIEXPORT jint Java_app_organicmaps_sdk_Framework_nativeGetBackgroundTilesCacheSizeMB(JNIEnv *, jclass)
{
  return static_cast<jint>(frm()->GetBackgroundTilesCacheSize());
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeIsBackgroundTilesEnabled(JNIEnv *, jclass)
{
  return static_cast<jboolean>(frm()->IsBackgroundTilesEnabled());
}

JNIEXPORT jint Java_app_organicmaps_sdk_Framework_nativeGetBackgroundTilesAreaOpacity(JNIEnv *, jclass)
{
  return static_cast<jint>(frm()->GetBackgroundTilesAreaOpacity());
}

JNIEXPORT jstring Java_app_organicmaps_sdk_Framework_nativeGetParsedBackUrl(JNIEnv * env, jclass)
{
  std::string const & backUrl = frm()->GetParsedBackUrl();
  return (backUrl.empty()) ? nullptr : jni::ToJavaString(env, backUrl);
}

JNIEXPORT jdoubleArray Java_app_organicmaps_sdk_Framework_nativeGetParsedCenterLatLon(JNIEnv * env, jclass)
{
  ms::LatLon const center = frm()->GetParsedCenterLatLon();
  if (!center.IsValid())
    return nullptr;

  double latlon[] = {center.m_lat, center.m_lon};
  jdoubleArray jLatLon = env->NewDoubleArray(2);
  env->SetDoubleArrayRegion(jLatLon, 0, 2, latlon);

  return jLatLon;
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativePlacePageActivationListener(JNIEnv * env, jclass,
                                                                                    jobject jListener)
{
  LOG(LINFO, ("Set global map object listener"));
  g_placePageActivationListener = env->NewGlobalRef(jListener);
  // void onPlacePageActivated(MapObject object);
  jmethodID const activatedId = jni::GetMethodID(env, g_placePageActivationListener, "onPlacePageActivated",
                                                 "(Lapp/organicmaps/sdk/widget/placepage/PlacePageData;)V");
  // void onPlacePageDeactivated();
  jmethodID const deactivateId = jni::GetMethodID(env, g_placePageActivationListener, "onPlacePageDeactivated", "()V");
  // void onPlacePageDeactivated();
  jmethodID const switchFullscreenId =
      jni::GetMethodID(env, g_placePageActivationListener, "onSwitchFullScreenMode", "()V");
  auto const fillPlacePage = [activatedId]()
  {
    JNIEnv * env = jni::GetEnv();
    auto const & info = frm()->GetCurrentPlacePageInfo();
    jni::TScopedLocalRef placePageDataRef(env, nullptr);
    placePageDataRef.reset(CreateMapObject(env, info));
    env->CallVoidMethod(g_placePageActivationListener, activatedId, placePageDataRef.get());
  };
  auto const closePlacePage = [deactivateId]()
  {
    JNIEnv * env = jni::GetEnv();
    env->CallVoidMethod(g_placePageActivationListener, deactivateId);
  };
  auto const switchFullscreen = [switchFullscreenId]()
  {
    JNIEnv * env = jni::GetEnv();
    env->CallVoidMethod(g_placePageActivationListener, switchFullscreenId);
  };

  frm()->SetPlacePageListeners(fillPlacePage, closePlacePage, fillPlacePage, switchFullscreen);
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeRemovePlacePageActivationListener(JNIEnv * env, jclass,
                                                                                          jobject jListener)
{
  if (g_placePageActivationListener == nullptr)
    return;

  if (!env->IsSameObject(g_placePageActivationListener, jListener))
    return;

  frm()->SetPlacePageListeners({} /* onOpen */, {} /* onClose */, {} /* onUpdate */, {} /* onSwitchFullScreen */);
  LOG(LINFO, ("Remove global map object listener"));
  env->DeleteGlobalRef(g_placePageActivationListener);
  g_placePageActivationListener = nullptr;
}

JNIEXPORT jstring Java_app_organicmaps_sdk_Framework_nativeGetGeoUri(JNIEnv * env, jclass, jdouble lat, jdouble lon,
                                                                     jdouble zoomLevel, jstring name)
{
  ::Framework * fr = frm();
  double const scale = (zoomLevel > 0 ? zoomLevel : fr->GetDrawScale());
  std::string const url = ge0::GenerateGeoUri(lat, lon, scale, jni::ToNativeString(env, name));
  return jni::ToJavaString(env, url);
}

static jobject ShareResultToJava(JNIEnv * env, share::Result const & r)
{
  static jclass const shareDataClass = jni::GetGlobalClassRef(env, "app/organicmaps/sdk/Framework$ShareData");
  // ShareData(String text, String html, String subjectBasis, boolean isMyPosition)
  static jmethodID const shareDataCtor =
      jni::GetConstructorID(env, shareDataClass, "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Z)V");

  jni::TScopedLocalRef text(env, jni::ToJavaString(env, r.m_text));
  jni::TScopedLocalRef html(env, jni::ToJavaString(env, r.m_html));
  jni::TScopedLocalRef subjectBasis(env, jni::ToJavaString(env, r.m_subjectBasis));
  return env->NewObject(shareDataClass, shareDataCtor, text.get(), html.get(), subjectBasis.get(),
                        static_cast<jboolean>(r.m_isMyPosition));
}

JNIEXPORT jobject Java_app_organicmaps_sdk_Framework_nativeGetShareData(JNIEnv * env, jclass)
{
  return ShareResultToJava(env, frm()->GetShareData(frm()->GetCurrentPlacePageInfo()));
}

JNIEXPORT jobject Java_app_organicmaps_sdk_Framework_nativeGetShareDataForMyPosition(JNIEnv * env, jclass, jdouble lat,
                                                                                     jdouble lon)
{
  return ShareResultToJava(env, frm()->GetShareDataForMyPosition({lat, lon}));
}

JNIEXPORT jobject Java_app_organicmaps_sdk_Framework_nativeGetShareDataForBookmark(JNIEnv * env, jclass, jlong id)
{
  return ShareResultToJava(env, frm()->GetShareDataForBookmark(static_cast<kml::MarkId>(id)));
}

JNIEXPORT jobject Java_app_organicmaps_sdk_Framework_nativeGetDistanceAndAzimuth(JNIEnv * env, jclass, jdouble merX,
                                                                                 jdouble merY, jdouble cLat,
                                                                                 jdouble cLon, jdouble north)
{
  platform::Distance distance;
  double azimut = -1.0;
  frm()->GetDistanceAndAzimut(m2::PointD(merX, merY), cLat, cLon, north, distance, azimut);

  static jclass const daClazz = jni::GetGlobalClassRef(env, "app/organicmaps/sdk/bookmarks/data/DistanceAndAzimut");
  // Java signature : DistanceAndAzimut(Distance distance, double azimuth)
  static jmethodID const methodID = jni::GetConstructorID(env, daClazz, "(Lapp/organicmaps/sdk/util/Distance;D)V");

  return env->NewObject(daClazz, methodID, ToJavaDistance(env, distance), static_cast<jdouble>(azimut));
}

JNIEXPORT jobject Java_app_organicmaps_sdk_Framework_nativeGetDistanceAndAzimuthFromLatLon(JNIEnv * env, jclass clazz,
                                                                                           jdouble lat, jdouble lon,
                                                                                           jdouble cLat, jdouble cLon,
                                                                                           jdouble north)
{
  double const merY = mercator::LatToY(lat);
  double const merX = mercator::LonToX(lon);
  return Java_app_organicmaps_sdk_Framework_nativeGetDistanceAndAzimuth(env, clazz, merX, merY, cLat, cLon, north);
}

// Resolve the mwm region id for a point; needed to gate region-specific formats (e.g. OS Grid).
static storage::CountryId RegionAt(jdouble lat, jdouble lon)
{
  return frm()->GetCountryInfoGetter().GetRegionCountryId(mercator::FromLatLon(lat, lon));
}

JNIEXPORT jint Java_app_organicmaps_sdk_Framework_nativeGetSpeedLimitSignType(JNIEnv *, jclass, jdouble lat,
                                                                              jdouble lon)
{
  auto const mwmId = frm()->GetDataSource().GetMwmIdByCountryFile(platform::CountryFile(RegionAt(lat, lon)));
  auto const type = mwmId.IsAlive() ? mwmId.GetInfo()->GetRegionData().GetSpeedLimitSignType()
                                    : feature::RegionData::SpeedLimitSignType::Vienna;
  return static_cast<jint>(type);
}

JNIEXPORT jstring Java_app_organicmaps_sdk_Framework_nativeFormatLatLon(JNIEnv * env, jclass, jdouble lat, jdouble lon,
                                                                        jint formatId)
{
  // Bare value (no label) for a single format; used for the RoutingController point titles (decimal).
  auto const value = place_page::FormatCoordinateValue(static_cast<place_page::CoordinatesFormat>(formatId), {lat, lon},
                                                       RegionAt(lat, lon));
  return value.empty() ? nullptr : jni::ToJavaString(env, value);  // empty => unavailable here; the UI skips it.
}

JNIEXPORT jobjectArray Java_app_organicmaps_sdk_Framework_nativeGetCoordinateFormats(JNIEnv * env, jclass, jdouble lat,
                                                                                     jdouble lon)
{
  // Every format available at this point, in display order, each with its labelled display string and
  // its bare value. The place page renders, cycles and copies over this list, so a refresh or a tap
  // costs a single region polygon lookup (done once here), not one per format or per action. Always
  // non-empty: the decimal formats apply everywhere.
  auto const entries = place_page::GetAvailableCoordinateFormats({lat, lon}, RegionAt(lat, lon));

  static jclass const entryClass =
      jni::GetGlobalClassRef(env, "app/organicmaps/sdk/widget/placepage/CoordinatesFormatEntry");
  // CoordinatesFormatEntry(int id, String display, String value)
  static jmethodID const entryCtor = jni::GetConstructorID(env, entryClass, "(ILjava/lang/String;Ljava/lang/String;)V");

  auto const count = static_cast<jsize>(entries.size());
  jobjectArray const result = env->NewObjectArray(count, entryClass, nullptr);
  for (jsize i = 0; i < count; ++i)
  {
    auto const & e = entries[i];
    jni::TScopedLocalRef display(env, jni::ToJavaString(env, e.m_display));
    jni::TScopedLocalRef value(env, jni::ToJavaString(env, e.m_value));
    jni::TScopedLocalRef item(
        env, env->NewObject(entryClass, entryCtor, static_cast<jint>(e.m_format), display.get(), value.get()));
    env->SetObjectArrayElement(result, i, item.get());
  }
  return result;
}

JNIEXPORT jstring Java_app_organicmaps_sdk_Framework_nativeFormatAltitude(JNIEnv * env, jclass, jdouble alt)
{
  return jni::ToJavaString(env, platform::Distance::FormatAltitude(alt));
}

JNIEXPORT jstring Java_app_organicmaps_sdk_Framework_nativeFormatSpeed(JNIEnv * env, jclass, jdouble speed)
{
  auto const units = measurement_utils::GetMeasurementUnits();
  return jni::ToJavaString(
      env, measurement_utils::FormatSpeedNumeric(speed, units) + " " + platform::GetLocalizedSpeedUnits(units));
}

/*
JNIEXPORT jobject JNICALL
Java_app_organicmaps_sdk_Framework_nativeGetOutdatedCountriesString(JNIEnv * env, jclass)
{
  return jni::ToJavaString(env, g_framework->GetOutdatedCountriesString());
}

JNIEXPORT jobjectArray JNICALL
Java_app_organicmaps_sdk_Framework_nativeGetOutdatedCountries(JNIEnv * env, jclass)
{
  vector<Country const *> countries;
  Storage const & storage = g_framework->GetStorage();
  storage.GetOutdatedCountries(countries);

  vector<string> ids;
  for (auto country : countries)
    ids.push_back(country->Name());

  return jni::ToJavaStringArray(env, ids);
}

JNIEXPORT jint JNICALL
Java_app_organicmaps_sdk_Framework_nativeToDoAfterUpdate(JNIEnv * env, jclass)
{
  return g_framework->ToDoAfterUpdate();
}

JNIEXPORT jboolean JNICALL
Java_app_organicmaps_sdk_Framework_nativeIsDataVersionChanged(JNIEnv * env, jclass)
{
  return frm()->IsDataVersionUpdated() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_app_organicmaps_sdk_Framework_nativeUpdateSavedDataVersion(JNIEnv * env, jclass)
{
  frm()->UpdateSavedDataVersion();
}
*/

JNIEXPORT jlong Java_app_organicmaps_sdk_Framework_nativeGetDataVersion(JNIEnv * env, jclass)
{
  return frm()->GetCurrentDataVersion();
}

JNIEXPORT jint Java_app_organicmaps_sdk_Framework_nativeGetDrawScale(JNIEnv * env, jclass)
{
  return static_cast<jint>(frm()->GetDrawScale());
}

JNIEXPORT jdouble Java_app_organicmaps_sdk_Framework_nativeGetMapAngle(JNIEnv * env, jclass)
{
  return static_cast<jdouble>(frm()->GetMapAngle());
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativePokeSearchInViewport(JNIEnv * env, jclass)
{
  frm()->GetSearchAPI().PokeSearchInViewport();
}

JNIEXPORT jdoubleArray Java_app_organicmaps_sdk_Framework_nativeGetScreenRectCenter(JNIEnv * env, jclass)
{
  m2::PointD const center = frm()->GetViewportCenter();

  double latlon[] = {mercator::YToLat(center.y), mercator::XToLon(center.x)};
  jdoubleArray jLatLon = env->NewDoubleArray(2);
  env->SetDoubleArrayRegion(jLatLon, 0, 2, latlon);

  return jLatLon;
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeRestoreDownloadQueue(JNIEnv * env, jclass)
{
  frm()->GetStorage().RestoreDownloadQueue();
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeShowTrackRect(JNIEnv * env, jclass, jlong track)
{
  frm()->ShowTrack(static_cast<kml::TrackId>(track));
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeShowAreaRect(JNIEnv *, jclass, jlong areaId)
{
  frm()->ShowArea(static_cast<kml::AreaId>(areaId));
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeSelectTrackCandidate(JNIEnv *, jclass, jint index)
{
  if (!frm()->HasPlacePageInfo())
    return;
  auto const & candidates = frm()->GetCurrentPlacePageInfo().GetTrackCandidates();
  auto const idx = static_cast<size_t>(index);
  if (idx >= candidates.size())
    return;
  auto const & c = candidates[idx];
  frm()->SelectTrackCandidate(c.m_trackId, c.m_relationId);
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeSaveRoute(JNIEnv *, jclass)
{
  return frm()->SaveRoute();
}

JNIEXPORT jstring Java_app_organicmaps_sdk_Framework_nativeGetBookmarkDir(JNIEnv * env, jclass)
{
  return jni::ToJavaString(env, GetPlatform().SettingsDir().c_str());
}

JNIEXPORT jstring Java_app_organicmaps_sdk_Framework_nativeGetWritableDir(JNIEnv * env, jclass)
{
  return jni::ToJavaString(env, GetPlatform().WritableDir().c_str());
}

JNIEXPORT jstring Java_app_organicmaps_sdk_Framework_nativeGetSettingsDir(JNIEnv * env, jclass)
{
  return jni::ToJavaString(env, GetPlatform().SettingsDir().c_str());
}

JNIEXPORT jstring Java_app_organicmaps_sdk_Framework_nativeGetDataFileExt(JNIEnv * env, jclass)
{
  return jni::ToJavaString(env, DATA_FILE_EXTENSION);
}

JNIEXPORT jobjectArray Java_app_organicmaps_sdk_Framework_nativeGetMovableFilesExts(JNIEnv * env, jclass)
{
  std::vector<std::string> exts = {DATA_FILE_EXTENSION, TERRAIN_FILE_EXT, FONT_FILE_EXTENSION};
  platform::CountryIndexes::GetIndexesExts(exts);
  return jni::ToJavaStringArray(env, exts);
}

JNIEXPORT jobjectArray Java_app_organicmaps_sdk_Framework_nativeGetBookmarksFilesExts(JNIEnv * env, jclass)
{
  static auto constexpr kExtensions =
      std::to_array({kKmzExtension, kKmlExtension, kKmbExtension, kGpxExtension, kGeoJsonExtension, kJsonExtension});
  return jni::ToJavaArray(env, jni::GetStringClass(env), kExtensions,
                          [](JNIEnv * env, std::string_view ext) { return jni::ToJavaString(env, ext); });
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeChangeWritableDir(JNIEnv * env, jclass, jstring jNewPath)
{
  std::string newPath = jni::ToNativeString(env, jNewPath);
  g_framework->RemoveLocalMaps();
  android::Platform::Instance().SetWritableDir(newPath);
  g_framework->AddLocalMaps();
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeIsRoutingActive(JNIEnv * env, jclass)
{
  return frm()->GetRoutingManager().IsRoutingActive();
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeIsRoutingFollowing(JNIEnv *, jclass)
{
  return frm()->GetRoutingManager().IsRoutingFollowing();
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeIsRouteBuilding(JNIEnv * env, jclass)
{
  return frm()->GetRoutingManager().IsRouteBuilding();
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeIsRouteBuilt(JNIEnv * env, jclass)
{
  return frm()->GetRoutingManager().IsRouteBuilt();
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeCloseRouting(JNIEnv * env, jclass)
{
  frm()->GetRoutingManager().CloseRouting(true /* remove route points */);
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeBuildRoute(JNIEnv * env, jclass)
{
  frm()->GetRoutingManager().BuildRoute();
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeFollowRoute(JNIEnv * env, jclass)
{
  frm()->GetRoutingManager().FollowRoute();
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeDisableFollowing(JNIEnv * env, jclass)
{
  frm()->GetRoutingManager().DisableFollowMode();
}

JNIEXPORT jint Java_app_organicmaps_sdk_Framework_nativeNavigateTrack(JNIEnv *, jclass, jlong trackId)
{
  return static_cast<jint>(frm()->GetRoutingManager().NavigateTrack(static_cast<kml::TrackId>(trackId)));
}

JNIEXPORT jint Java_app_organicmaps_sdk_Framework_nativeResetFollowedTrackToPlanning(JNIEnv *, jclass)
{
  return static_cast<jint>(frm()->GetRoutingManager().ResetFollowedTrackToPlanning());
}

JNIEXPORT jint Java_app_organicmaps_sdk_Framework_nativeUpdateFollowedTrackEntryAt(JNIEnv *, jclass,
                                                                                   jdouble distanceMeters)
{
  return static_cast<jint>(frm()->GetRoutingManager().UpdateFollowedTrackEntryAt(distanceMeters));
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeStartFollowedTrack(JNIEnv *, jclass)
{
  auto & manager = frm()->GetRoutingManager();
  ASSERT(manager.IsFollowingTrack(), ());
  manager.FollowRoute();
  return manager.IsRoutingFollowing() || manager.IsStartingFollowedTrack();
}

JNIEXPORT jint Java_app_organicmaps_sdk_Framework_nativeReverseFollowedTrack(JNIEnv *, jclass)
{
  return static_cast<jint>(frm()->GetRoutingManager().ReverseFollowedTrack());
}

JNIEXPORT jint Java_app_organicmaps_sdk_Framework_nativeSetFollowTrackProfile(JNIEnv *, jclass, jint routerType)
{
  return static_cast<jint>(
      frm()->GetRoutingManager().SetFollowTrackProfile(static_cast<routing::RouterType>(routerType)));
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeIsFollowingTrack(JNIEnv *, jclass)
{
  return frm()->GetRoutingManager().IsFollowingTrack();
}

JNIEXPORT jobject Java_app_organicmaps_sdk_Framework_nativeGetFollowedTrackInfo(JNIEnv * env, jclass)
{
  auto const info = frm()->GetRoutingManager().GetFollowedTrackInfo();
  if (!info)
    return nullptr;

  static jclass const infoClass = jni::GetGlobalClassRef(env, "app/organicmaps/sdk/routing/FollowedTrackInfo");
  static jmethodID const infoCtor = jni::GetConstructorID(env, infoClass, "(JLjava/lang/String;DZZZZ)V");

  jni::TScopedLocalRef const name(env, jni::ToJavaStringWithSupplementalCharsFix(env, info->m_name));
  return env->NewObject(infoClass, infoCtor, static_cast<jlong>(info->m_id), name.get(),
                        static_cast<jdouble>(info->m_entryDistanceM), static_cast<jboolean>(info->m_reversed),
                        static_cast<jboolean>(info->m_canReverse), static_cast<jboolean>(info->m_endsAtGap),
                        static_cast<jboolean>(info->m_id == kml::kTempRelationTrackId));
}

JNIEXPORT jint Java_app_organicmaps_sdk_Framework_nativeGetRenderRouterType(JNIEnv *, jclass)
{
  return static_cast<jint>(frm()->GetRoutingManager().GetRenderRouterType());
}

JNIEXPORT jobjectArray Java_app_organicmaps_sdk_Framework_nativeGenerateNotifications(JNIEnv * env, jclass,
                                                                                      jboolean announceStreets)
{
  ::Framework * fr = frm();
  if (!fr->GetRoutingManager().IsRoutingActive())
    return nullptr;

  std::vector<std::string> notifications;
  fr->GetRoutingManager().GenerateNotifications(notifications, announceStreets);
  if (notifications.empty())
    return nullptr;

  return jni::ToJavaStringArray(env, notifications);
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeSetSpeedCamManagerMode(JNIEnv * env, jclass, jint mode)
{
  frm()->GetRoutingManager().GetSpeedCamManager().SetMode(static_cast<routing::SpeedCameraManagerMode>(mode));
}

JNIEXPORT jint Java_app_organicmaps_sdk_Framework_nativeGetSpeedCamManagerMode(JNIEnv * env, jclass)
{
  return static_cast<jint>(frm()->GetRoutingManager().GetSpeedCamManager().GetMode());
}

JNIEXPORT jobject Java_app_organicmaps_sdk_Framework_nativeGetRouteFollowingInfo(JNIEnv * env, jclass)
{
  RoutingManager & rm = frm()->GetRoutingManager();
  if (!rm.IsRoutingActive())
    return nullptr;

  routing::FollowingInfo info;
  rm.GetRouteFollowingInfo(info);
  if (!info.IsValid())
    return nullptr;

  return routing_jni::CreateRoutingInfo(env, info, rm);
}

JNIEXPORT jobjectArray Java_app_organicmaps_sdk_Framework_nativeGetRouteJunctionPoints(JNIEnv * env, jclass,
                                                                                       jdouble maxDistM)
{
  std::vector<geometry::PointWithAltitude> points;
  if (!frm()->GetRoutingManager().RoutingSession().GetRouteJunctionPoints(points))
  {
    LOG(LWARNING, ("Can't get the route junction points"));
    return nullptr;
  }

  std::vector<geometry::PointWithAltitude> result;
  result.reserve(points.size());
  result.push_back(points[0]);
  for (size_t i = 1; i < points.size(); ++i)
  {
    double const dist = ms::DistanceOnEarth(points[i - 1].ToLatLon(), points[i].ToLatLon());
    if (dist > maxDistM)
    {
      int const steps = static_cast<int>(dist / maxDistM) + 1;
      for (int s = 1; s < steps; ++s)
        result.push_back(points[i - 1].Interpolate(points[i], static_cast<double>(s) / steps));
    }
    result.push_back(points[i]);
  }

  return routing_jni::CreateJunctionInfoArray(env, result);
}

namespace
{
jobjectArray CreateDistanceMatrixResponse(JNIEnv * env, routing::DistanceMatrixResult const & result, jsize stopLen)
{
  jclass const doubleArrayClass = env->FindClass("[D");
  if (!doubleArrayClass)
    return nullptr;

  jobjectArray jDistMatrix = env->NewObjectArray(stopLen, doubleArrayClass, nullptr);
  jobjectArray jDurMatrix = env->NewObjectArray(stopLen, doubleArrayClass, nullptr);

  if (!jDistMatrix || !jDurMatrix)
    return nullptr;

  for (jsize i = 0; i < stopLen; ++i)
  {
    jdoubleArray jDistRow = env->NewDoubleArray(stopLen);
    jdoubleArray jDurRow = env->NewDoubleArray(stopLen);

    if (!jDistRow || !jDurRow)
      return nullptr;

    env->SetDoubleArrayRegion(jDistRow, 0, stopLen, result.m_distancesMeters[i].data());
    env->SetDoubleArrayRegion(jDurRow, 0, stopLen, result.m_durationsSeconds[i].data());

    env->SetObjectArrayElement(jDistMatrix, i, jDistRow);
    env->SetObjectArrayElement(jDurMatrix, i, jDurRow);

    env->DeleteLocalRef(jDistRow);
    env->DeleteLocalRef(jDurRow);
  }

  jclass const objectClass = env->FindClass("java/lang/Object");
  jobjectArray jRetArray = env->NewObjectArray(3, objectClass, nullptr);
  if (!jRetArray)
    return nullptr;

  env->SetObjectArrayElement(jRetArray, 0, jDistMatrix);
  env->SetObjectArrayElement(jRetArray, 1, jDurMatrix);

  jclass const booleanClass = env->FindClass("java/lang/Boolean");
  jmethodID const valueOfMethod = env->GetStaticMethodID(booleanClass, "valueOf", "(Z)Ljava/lang/Boolean;");
  jobject jIsComplete = env->CallStaticObjectMethod(booleanClass, valueOfMethod, static_cast<jboolean>(result.m_isComplete));

  env->SetObjectArrayElement(jRetArray, 2, jIsComplete);

  env->DeleteLocalRef(objectClass);
  env->DeleteLocalRef(booleanClass);
  env->DeleteLocalRef(jIsComplete);
  env->DeleteLocalRef(jDistMatrix);
  env->DeleteLocalRef(jDurMatrix);
  env->DeleteLocalRef(doubleArrayClass);

  return jRetArray;
}
jobjectArray CalculateRoadDistanceMatrixJni(JNIEnv * env, jdoubleArray jLats, jdoubleArray jLons,
                                            jobject jProgressListener)
{
  if (!jLats || !jLons)
    return nullptr;

  jsize const latLen = env->GetArrayLength(jLats);
  jsize const lonLen = env->GetArrayLength(jLons);
  if (latLen != lonLen)
    return nullptr;

  std::vector<jdouble> lats(latLen);
  std::vector<jdouble> lons(lonLen);
  if (latLen > 0)
  {
    env->GetDoubleArrayRegion(jLats, 0, latLen, lats.data());
    env->GetDoubleArrayRegion(jLons, 0, lonLen, lons.data());
  }

  std::vector<ms::LatLon> stops;
  stops.reserve(latLen);
  for (jsize i = 0; i < latLen; ++i)
    stops.emplace_back(lats[i], lons[i]);

  routing::DistanceMatrixProgressCallback progressCallback;
  if (jProgressListener != nullptr)
  {
    jclass const listenerClass = env->FindClass("app/organicmaps/sdk/routing/DistanceMatrixProgressListener");
    if (listenerClass != nullptr)
    {
      jmethodID const onProgressMethod = env->GetMethodID(listenerClass, "onProgress", "(II)V");
      env->DeleteLocalRef(listenerClass);
      if (onProgressMethod != nullptr)
      {
        progressCallback = [env, jProgressListener, onProgressMethod](size_t completedEntries, size_t totalEntries)
        {
          env->CallVoidMethod(jProgressListener, onProgressMethod,
                              static_cast<jint>(completedEntries),
                              static_cast<jint>(totalEntries));
          if (env->ExceptionCheck())
          {
            env->ExceptionDescribe();
            env->ExceptionClear();
          }
        };
      }
    }
    else if (env->ExceptionCheck())
    {
      env->ExceptionDescribe();
      env->ExceptionClear();
    }
  }

  auto & rm = frm()->GetRoutingManager();
  auto const result = rm.CalculateRoadDistanceMatrix(stops, progressCallback);

  return CreateDistanceMatrixResponse(env, result, latLen);
}
}  // namespace

JNIEXPORT jobjectArray Java_app_organicmaps_sdk_Framework_nativeCalculateRoadDistanceMatrix(
    JNIEnv * env, jclass clazz, jdoubleArray jLats, jdoubleArray jLons)
{
  return CalculateRoadDistanceMatrixJni(env, jLats, jLons, nullptr);
}

JNIEXPORT jobjectArray Java_app_organicmaps_sdk_Framework_nativeCalculateRoadDistanceMatrixWithProgress(
    JNIEnv * env, jclass clazz, jdoubleArray jLats, jdoubleArray jLons, jobject jProgressListener)
{
  return CalculateRoadDistanceMatrixJni(env, jLats, jLons, jProgressListener);
}

JNIEXPORT jobjectArray Java_app_organicmaps_sdk_Framework_nativeCalculateGeodesicDistanceMatrix(
    JNIEnv * env, jclass clazz, jdoubleArray jLats, jdoubleArray jLons, jdouble speedKmph)
{
  if (!jLats || !jLons)
    return nullptr;

  jsize const latLen = env->GetArrayLength(jLats);
  jsize const lonLen = env->GetArrayLength(jLons);
  if (latLen != lonLen)
    return nullptr;

  std::vector<jdouble> lats(latLen);
  std::vector<jdouble> lons(lonLen);
  if (latLen > 0)
  {
    env->GetDoubleArrayRegion(jLats, 0, latLen, lats.data());
    env->GetDoubleArrayRegion(jLons, 0, lonLen, lons.data());
  }

  std::vector<ms::LatLon> stops;
  stops.reserve(latLen);
  for (jsize i = 0; i < latLen; ++i)
    stops.emplace_back(lats[i], lons[i]);

  auto const result = routing::CalculateGeodesicDistanceMatrix(stops, speedKmph);

  return CreateDistanceMatrixResponse(env, result, latLen);
}

JNIEXPORT jobjectArray Java_app_organicmaps_sdk_Framework_nativeCalculateRoadPath(
    JNIEnv * env, jclass, jdoubleArray jLats, jdoubleArray jLons)
{
  if (!g_framework || !jLats || !jLons)
    return nullptr;

  jsize const latLen = env->GetArrayLength(jLats);
  jsize const lonLen = env->GetArrayLength(jLons);
  if (latLen != lonLen)
    return nullptr;

  std::vector<jdouble> lats(static_cast<size_t>(latLen));
  std::vector<jdouble> lons(static_cast<size_t>(lonLen));
  if (latLen > 0)
  {
    env->GetDoubleArrayRegion(jLats, 0, latLen, lats.data());
    env->GetDoubleArrayRegion(jLons, 0, lonLen, lons.data());
  }

  std::vector<ms::LatLon> stops;
  stops.reserve(static_cast<size_t>(latLen));
  for (jsize i = 0; i < latLen; ++i)
    stops.emplace_back(lats[static_cast<size_t>(i)], lons[static_cast<size_t>(i)]);

  auto const result = frm()->GetRoutingManager().CalculateRoadPath(stops);

  jclass const objectClass = env->FindClass("java/lang/Object");
  jclass const doubleArrayClass = env->FindClass("[D");
  jclass const doubleClass = env->FindClass("java/lang/Double");
  jclass const booleanClass = env->FindClass("java/lang/Boolean");
  if (!objectClass || !doubleArrayClass || !doubleClass || !booleanClass)
    return nullptr;

  jmethodID const doubleValueOf = env->GetStaticMethodID(doubleClass, "valueOf", "(D)Ljava/lang/Double;");
  jmethodID const booleanValueOf = env->GetStaticMethodID(booleanClass, "valueOf", "(Z)Ljava/lang/Boolean;");

  jobjectArray const jRetArray = env->NewObjectArray(4, objectClass, nullptr);
  jobject const jTotalDistance = env->CallStaticObjectMethod(doubleClass, doubleValueOf, result.m_totalDistanceMeters);
  jobject const jIsComplete =
      env->CallStaticObjectMethod(booleanClass, booleanValueOf, static_cast<jboolean>(result.m_isComplete));

  jsize const legCount = static_cast<jsize>(result.m_legPolylines.size());
  jobjectArray const jLegLats = env->NewObjectArray(legCount, doubleArrayClass, nullptr);
  jobjectArray const jLegLons = env->NewObjectArray(legCount, doubleArrayClass, nullptr);
  for (jsize legIdx = 0; legIdx < legCount; ++legIdx)
  {
    auto const & leg = result.m_legPolylines[static_cast<size_t>(legIdx)];
    jsize const ptCount = static_cast<jsize>(leg.size());
    jdoubleArray const jPtLats = env->NewDoubleArray(ptCount);
    jdoubleArray const jPtLons = env->NewDoubleArray(ptCount);
    if (ptCount > 0)
    {
      std::vector<jdouble> ptLats(static_cast<size_t>(ptCount));
      std::vector<jdouble> ptLons(static_cast<size_t>(ptCount));
      for (jsize ptIdx = 0; ptIdx < ptCount; ++ptIdx)
      {
        ptLats[static_cast<size_t>(ptIdx)] = leg[static_cast<size_t>(ptIdx)].m_lat;
        ptLons[static_cast<size_t>(ptIdx)] = leg[static_cast<size_t>(ptIdx)].m_lon;
      }
      env->SetDoubleArrayRegion(jPtLats, 0, ptCount, ptLats.data());
      env->SetDoubleArrayRegion(jPtLons, 0, ptCount, ptLons.data());
    }
    env->SetObjectArrayElement(jLegLats, legIdx, jPtLats);
    env->SetObjectArrayElement(jLegLons, legIdx, jPtLons);
    env->DeleteLocalRef(jPtLats);
    env->DeleteLocalRef(jPtLons);
  }

  env->SetObjectArrayElement(jRetArray, 0, jTotalDistance);
  env->SetObjectArrayElement(jRetArray, 1, jLegLats);
  env->SetObjectArrayElement(jRetArray, 2, jLegLons);
  env->SetObjectArrayElement(jRetArray, 3, jIsComplete);

  env->DeleteLocalRef(jTotalDistance);
  env->DeleteLocalRef(jLegLats);
  env->DeleteLocalRef(jLegLons);
  env->DeleteLocalRef(jIsComplete);
  env->DeleteLocalRef(objectClass);
  env->DeleteLocalRef(doubleArrayClass);
  env->DeleteLocalRef(doubleClass);
  env->DeleteLocalRef(booleanClass);

  return jRetArray;
}

JNIEXPORT jdouble Java_app_organicmaps_sdk_Framework_nativeCalculateRoadPathDistanceMeters(
    JNIEnv * env, jclass, jdoubleArray jLats, jdoubleArray jLons)
{
  if (!g_framework || !jLats || !jLons)
    return -1.0;

  jsize const latLen = env->GetArrayLength(jLats);
  jsize const lonLen = env->GetArrayLength(jLons);
  if (latLen != lonLen)
    return -1.0;
  if (latLen < 2)
    return 0.0;

  std::vector<jdouble> lats(static_cast<size_t>(latLen));
  std::vector<jdouble> lons(static_cast<size_t>(lonLen));
  env->GetDoubleArrayRegion(jLats, 0, latLen, lats.data());
  env->GetDoubleArrayRegion(jLons, 0, lonLen, lons.data());

  std::vector<ms::LatLon> stops;
  stops.reserve(static_cast<size_t>(latLen));
  for (jsize i = 0; i < latLen; ++i)
    stops.emplace_back(lats[static_cast<size_t>(i)], lons[static_cast<size_t>(i)]);

  return frm()->GetRoutingManager().CalculateRoadPathDistanceMeters(stops);
}

JNIEXPORT jobjectArray Java_app_organicmaps_sdk_Framework_nativeCalculateRoadLegs(
    JNIEnv * env, jclass, jdoubleArray jFromLats, jdoubleArray jFromLons,
    jdoubleArray jToLats, jdoubleArray jToLons, jboolean jIncludePolylines,
    jobject jProgressListener, jobject jCancelChecker)
{
  if (!g_framework || !jFromLats || !jFromLons || !jToLats || !jToLons)
    return nullptr;

  jsize const pairCount = env->GetArrayLength(jFromLats);
  if (env->GetArrayLength(jFromLons) != pairCount ||
      env->GetArrayLength(jToLats) != pairCount ||
      env->GetArrayLength(jToLons) != pairCount)
    return nullptr;

  std::vector<jdouble> fromLats(static_cast<size_t>(pairCount));
  std::vector<jdouble> fromLons(static_cast<size_t>(pairCount));
  std::vector<jdouble> toLats(static_cast<size_t>(pairCount));
  std::vector<jdouble> toLons(static_cast<size_t>(pairCount));
  if (pairCount > 0)
  {
    env->GetDoubleArrayRegion(jFromLats, 0, pairCount, fromLats.data());
    env->GetDoubleArrayRegion(jFromLons, 0, pairCount, fromLons.data());
    env->GetDoubleArrayRegion(jToLats, 0, pairCount, toLats.data());
    env->GetDoubleArrayRegion(jToLons, 0, pairCount, toLons.data());
  }

  std::vector<routing::RoadLegPair> pairs;
  pairs.reserve(static_cast<size_t>(pairCount));
  for (jsize i = 0; i < pairCount; ++i)
  {
    size_t const idx = static_cast<size_t>(i);
    pairs.push_back({ms::LatLon(fromLats[idx], fromLons[idx]), ms::LatLon(toLats[idx], toLons[idx])});
  }

  routing::DistanceMatrixProgressCallback progressCallback;
  if (jProgressListener != nullptr)
  {
    jclass const listenerClass = env->FindClass("app/organicmaps/sdk/routing/DistanceMatrixProgressListener");
    if (listenerClass != nullptr)
    {
      jmethodID const onProgressMethod = env->GetMethodID(listenerClass, "onProgress", "(II)V");
      env->DeleteLocalRef(listenerClass);
      if (onProgressMethod != nullptr)
      {
        progressCallback = [env, jProgressListener, onProgressMethod](size_t completedEntries, size_t totalEntries)
        {
          env->CallVoidMethod(jProgressListener, onProgressMethod,
                              static_cast<jint>(completedEntries),
                              static_cast<jint>(totalEntries));
          if (env->ExceptionCheck())
          {
            env->ExceptionDescribe();
            env->ExceptionClear();
          }
        };
      }
    }
    else if (env->ExceptionCheck())
    {
      env->ExceptionDescribe();
      env->ExceptionClear();
    }
  }

  std::function<bool()> isCancelled;
  if (jCancelChecker != nullptr)
  {
    jclass const cancelClass = env->FindClass("app/organicmaps/sdk/routing/RoadLegsCancelChecker");
    if (cancelClass != nullptr)
    {
      jmethodID const isCanceledMethod = env->GetMethodID(cancelClass, "isCanceled", "()Z");
      env->DeleteLocalRef(cancelClass);
      if (isCanceledMethod != nullptr)
      {
        isCancelled = [env, jCancelChecker, isCanceledMethod]() -> bool
        {
          jboolean const canceled = env->CallBooleanMethod(jCancelChecker, isCanceledMethod);
          if (env->ExceptionCheck())
          {
            env->ExceptionDescribe();
            env->ExceptionClear();
            return true;
          }
          return canceled != JNI_FALSE;
        };
      }
    }
    else if (env->ExceptionCheck())
    {
      env->ExceptionDescribe();
      env->ExceptionClear();
    }
  }

  bool const includePolylines = jIncludePolylines != JNI_FALSE;
  auto const result = frm()->GetRoutingManager().CalculateRoadLegs(
      pairs, includePolylines, progressCallback, isCancelled);

  jclass const objectClass = env->FindClass("java/lang/Object");
  jclass const doubleArrayClass = env->FindClass("[D");
  jclass const booleanClass = env->FindClass("java/lang/Boolean");
  if (!objectClass || !doubleArrayClass || !booleanClass)
    return nullptr;

  jmethodID const booleanValueOf = env->GetStaticMethodID(booleanClass, "valueOf", "(Z)Ljava/lang/Boolean;");

  jsize const outCount = static_cast<jsize>(result.m_distancesMeters.size());
  jdoubleArray const jDistances = env->NewDoubleArray(outCount);
  jdoubleArray const jDurations = env->NewDoubleArray(outCount);
  if (outCount > 0)
  {
    env->SetDoubleArrayRegion(jDistances, 0, outCount, result.m_distancesMeters.data());
    env->SetDoubleArrayRegion(jDurations, 0, outCount, result.m_durationsSeconds.data());
  }

  jsize const polyCount = static_cast<jsize>(result.m_legPolylines.size());
  jobjectArray const jLegLats = env->NewObjectArray(polyCount, doubleArrayClass, nullptr);
  jobjectArray const jLegLons = env->NewObjectArray(polyCount, doubleArrayClass, nullptr);
  for (jsize legIdx = 0; legIdx < polyCount; ++legIdx)
  {
    auto const & leg = result.m_legPolylines[static_cast<size_t>(legIdx)];
    jsize const ptCount = static_cast<jsize>(leg.size());
    jdoubleArray const jPtLats = env->NewDoubleArray(ptCount);
    jdoubleArray const jPtLons = env->NewDoubleArray(ptCount);
    if (ptCount > 0)
    {
      std::vector<jdouble> ptLats(static_cast<size_t>(ptCount));
      std::vector<jdouble> ptLons(static_cast<size_t>(ptCount));
      for (jsize ptIdx = 0; ptIdx < ptCount; ++ptIdx)
      {
        ptLats[static_cast<size_t>(ptIdx)] = leg[static_cast<size_t>(ptIdx)].m_lat;
        ptLons[static_cast<size_t>(ptIdx)] = leg[static_cast<size_t>(ptIdx)].m_lon;
      }
      env->SetDoubleArrayRegion(jPtLats, 0, ptCount, ptLats.data());
      env->SetDoubleArrayRegion(jPtLons, 0, ptCount, ptLons.data());
    }
    env->SetObjectArrayElement(jLegLats, legIdx, jPtLats);
    env->SetObjectArrayElement(jLegLons, legIdx, jPtLons);
    env->DeleteLocalRef(jPtLats);
    env->DeleteLocalRef(jPtLons);
  }

  jobject const jIsComplete =
      env->CallStaticObjectMethod(booleanClass, booleanValueOf, static_cast<jboolean>(result.m_isComplete));
  jobjectArray const jRetArray = env->NewObjectArray(5, objectClass, nullptr);
  env->SetObjectArrayElement(jRetArray, 0, jDistances);
  env->SetObjectArrayElement(jRetArray, 1, jDurations);
  env->SetObjectArrayElement(jRetArray, 2, jLegLats);
  env->SetObjectArrayElement(jRetArray, 3, jLegLons);
  env->SetObjectArrayElement(jRetArray, 4, jIsComplete);

  env->DeleteLocalRef(jDistances);
  env->DeleteLocalRef(jDurations);
  env->DeleteLocalRef(jLegLats);
  env->DeleteLocalRef(jLegLons);
  env->DeleteLocalRef(jIsComplete);
  env->DeleteLocalRef(objectClass);
  env->DeleteLocalRef(doubleArrayClass);
  env->DeleteLocalRef(booleanClass);

  return jRetArray;
}

namespace
{
void ClearCustomPinMarks(BookmarkManager & bmManager, BookmarkManager::EditSession & editSession)
{
  auto const & markIds = bmManager.GetUserMarkIds(UserMark::Type::CUSTOM_OVERLAY);
  std::vector<kml::MarkId> const ids(markIds.begin(), markIds.end());
  for (auto const markId : ids)
    editSession.DeleteUserMark(markId);
}

void ClearCustomPolylineTracks(BookmarkManager & bmManager, BookmarkManager::EditSession & editSession)
{
  auto const & trackIds = bmManager.GetTrackIds(UserMark::Type::CUSTOM_OVERLAY);
  std::vector<kml::TrackId> const ids(trackIds.begin(), trackIds.end());
  for (auto const trackId : ids)
    editSession.DeleteTrack(trackId);
}
}  // namespace

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeSetCustomPins(
    JNIEnv * env, jclass, jdoubleArray jLats, jdoubleArray jLons, jobjectArray jTitles, jobjectArray jSubtitles,
    jobjectArray jBadgeTexts, jintArray jStyles, jintArray jFillColors, jintArray jOutlineColors,
    jintArray jBadgeTextColors)
{
  if (!g_framework || !jLats || !jLons || !jTitles || !jSubtitles || !jBadgeTexts || !jStyles || !jFillColors ||
      !jOutlineColors || !jBadgeTextColors)
  {
    return;
  }

  jsize const count = env->GetArrayLength(jLats);
  if (env->GetArrayLength(jLons) != count || env->GetArrayLength(jTitles) != count ||
      env->GetArrayLength(jSubtitles) != count || env->GetArrayLength(jBadgeTexts) != count ||
      env->GetArrayLength(jStyles) != count || env->GetArrayLength(jFillColors) != count ||
      env->GetArrayLength(jOutlineColors) != count || env->GetArrayLength(jBadgeTextColors) != count)
  {
    return;
  }

  auto & bmManager = frm()->GetBookmarkManager();
  auto editSession = bmManager.GetEditSession();
  ClearCustomPinMarks(bmManager, editSession);
  if (count <= 0)
    return;

  auto const n = static_cast<size_t>(count);
  std::vector<jdouble> lats(n);
  std::vector<jdouble> lons(n);
  std::vector<jint> styles(n);
  std::vector<jint> fillColors(n);
  std::vector<jint> outlineColors(n);
  std::vector<jint> badgeTextColors(n);

  env->GetDoubleArrayRegion(jLats, 0, count, lats.data());
  env->GetDoubleArrayRegion(jLons, 0, count, lons.data());
  env->GetIntArrayRegion(jStyles, 0, count, styles.data());
  env->GetIntArrayRegion(jFillColors, 0, count, fillColors.data());
  env->GetIntArrayRegion(jOutlineColors, 0, count, outlineColors.data());
  env->GetIntArrayRegion(jBadgeTextColors, 0, count, badgeTextColors.data());

  editSession.SetIsVisible(UserMark::Type::CUSTOM_OVERLAY, true);

  auto const readString = [env](jobjectArray array, jsize index) -> std::string
  {
    jni::TScopedLocalRef const item(env, env->GetObjectArrayElement(array, index));
    if (!item)
      return {};
    return jni::ToNativeString(env, static_cast<jstring>(item.get()));
  };

  for (jsize i = 0; i < count; ++i)
  {
    auto const idx = static_cast<size_t>(i);
    auto * mark = editSession.CreateUserMark<CustomPinMark>(mercator::FromLatLon(lats[idx], lons[idx]));
    if (!mark)
      continue;

    CustomPinMark::Style style = CustomPinMark::Style::Circle;
    if (styles[idx] == static_cast<jint>(CustomPinMark::Style::Start))
      style = CustomPinMark::Style::Start;
    else if (styles[idx] == static_cast<jint>(CustomPinMark::Style::Finish))
      style = CustomPinMark::Style::Finish;

    mark->SetStyle(style);
    mark->SetTitle(readString(jTitles, i), readString(jSubtitles, i));
    mark->SetBadgeText(readString(jBadgeTexts, i));
    mark->SetColors(dp::Color::FromARGB(static_cast<uint32_t>(fillColors[idx])),
                    dp::Color::FromARGB(static_cast<uint32_t>(outlineColors[idx])),
                    dp::Color::FromARGB(static_cast<uint32_t>(badgeTextColors[idx])));
    mark->SetIndex(static_cast<uint32_t>(i));
  }
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeClearCustomPins(JNIEnv *, jclass)
{
  if (!g_framework)
    return;
  auto & bmManager = frm()->GetBookmarkManager();
  auto editSession = bmManager.GetEditSession();
  ClearCustomPinMarks(bmManager, editSession);
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeSetCustomPinClickListener(JNIEnv * env, jclass,
                                                                                  jobject listener)
{
  if (!g_framework)
    return;

  if (!listener)
  {
    frm()->SetCustomPinClickListener({});
    return;
  }

  jmethodID const methodId = jni::GetMethodID(env, listener, "onCustomPinClicked", "(I)V");
  ASSERT(methodId, ());
  auto listenerRef = jni::make_global_ref(listener);
  frm()->SetCustomPinClickListener([listenerRef = std::move(listenerRef), methodId](uint32_t pinIndex)
  {
    JNIEnv * callbackEnv = jni::GetEnv();
    callbackEnv->CallVoidMethod(*listenerRef, methodId, static_cast<jint>(pinIndex));
  });
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeSetCustomPolylines(
    JNIEnv * env, jclass, jobjectArray jPolylineLats, jobjectArray jPolylineLons, jintArray jColors,
    jfloatArray jWidths, jintArray jOutlineColors, jfloatArray jOutlineWidths)
{
  if (!g_framework || !jPolylineLats || !jPolylineLons || !jColors || !jWidths || !jOutlineColors || !jOutlineWidths)
    return;

  jsize const count = env->GetArrayLength(jPolylineLats);
  if (env->GetArrayLength(jPolylineLons) != count || env->GetArrayLength(jColors) != count ||
      env->GetArrayLength(jWidths) != count || env->GetArrayLength(jOutlineColors) != count ||
      env->GetArrayLength(jOutlineWidths) != count)
  {
    return;
  }

  auto & bmManager = frm()->GetBookmarkManager();
  auto editSession = bmManager.GetEditSession();
  ClearCustomPolylineTracks(bmManager, editSession);
  if (count <= 0)
    return;

  auto const n = static_cast<size_t>(count);
  std::vector<jint> colors(n);
  std::vector<jfloat> widths(n);
  std::vector<jint> outlineColors(n);
  std::vector<jfloat> outlineWidths(n);

  env->GetIntArrayRegion(jColors, 0, count, colors.data());
  env->GetFloatArrayRegion(jWidths, 0, count, widths.data());
  env->GetIntArrayRegion(jOutlineColors, 0, count, outlineColors.data());
  env->GetFloatArrayRegion(jOutlineWidths, 0, count, outlineWidths.data());

  editSession.SetIsVisible(UserMark::Type::CUSTOM_OVERLAY, true);

  for (jsize i = 0; i < count; ++i)
  {
    jni::TScopedLocalRef const latsRef(env, env->GetObjectArrayElement(jPolylineLats, i));
    jni::TScopedLocalRef const lonsRef(env, env->GetObjectArrayElement(jPolylineLons, i));
    if (!latsRef || !lonsRef)
      continue;

    auto const jLats = static_cast<jdoubleArray>(latsRef.get());
    auto const jLons = static_cast<jdoubleArray>(lonsRef.get());
    jsize const ptCount = env->GetArrayLength(jLats);
    if (ptCount < 2 || env->GetArrayLength(jLons) != ptCount)
      continue;

    auto const idx = static_cast<size_t>(i);
    auto const width = static_cast<double>(widths[idx]);
    if (width <= 0.0)
      continue;

    std::vector<jdouble> ptLats(static_cast<size_t>(ptCount));
    std::vector<jdouble> ptLons(static_cast<size_t>(ptCount));
    env->GetDoubleArrayRegion(jLats, 0, ptCount, ptLats.data());
    env->GetDoubleArrayRegion(jLons, 0, ptCount, ptLons.data());

    std::vector<m2::PointD> mercatorPoints;
    mercatorPoints.reserve(static_cast<size_t>(ptCount));
    for (jsize p = 0; p < ptCount; ++p)
      mercatorPoints.push_back(mercator::FromLatLon(ptLats[static_cast<size_t>(p)], ptLons[static_cast<size_t>(p)]));

    kml::TrackData trackData;
    trackData.m_id = UserMarkIdStorage::Instance().GetNextCustomTrackId();
    trackData.m_geometry.FromPoints(mercatorPoints);
    trackData.m_visible = true;

    auto const outlineColor = dp::Color::FromARGB(static_cast<uint32_t>(outlineColors[idx]));
    auto const outlineWidth = static_cast<double>(outlineWidths[idx]);
    if (outlineWidth > 0.0 && outlineColor.GetAlpha() > 0)
    {
      kml::TrackLayer outlineLayer;
      outlineLayer.m_lineWidth = width + 2.0 * outlineWidth;
      outlineLayer.m_color.m_rgba = outlineColor.GetRGBA();
      trackData.m_layers.push_back(outlineLayer);
    }

    kml::TrackLayer mainLayer;
    mainLayer.m_lineWidth = width;
    mainLayer.m_color.m_rgba = dp::Color::FromARGB(static_cast<uint32_t>(colors[idx])).GetRGBA();
    trackData.m_layers.push_back(mainLayer);

    auto const * track = editSession.CreateTrack(std::move(trackData));
    if (track != nullptr)
      editSession.AttachTrack(track->GetId(), UserMark::Type::CUSTOM_OVERLAY);
  }
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeClearCustomPolylines(JNIEnv *, jclass)
{
  if (!g_framework)
    return;
  auto & bmManager = frm()->GetBookmarkManager();
  auto editSession = bmManager.GetEditSession();
  ClearCustomPolylineTracks(bmManager, editSession);
}

JNIEXPORT jobject Java_app_organicmaps_sdk_Framework_nativeGetRouteAltitudeData(JNIEnv * env, jclass)
{
  auto const & manager = frm()->GetRoutingManager();
  auto const data = manager.GetRouteElevationData();
  if (!data)
    return nullptr;
  auto const & ei = data->m_elevationInfo;
  auto const & statistics = data->m_statistics;

  static jclass const dataClass = jni::GetGlobalClassRef(env, "app/organicmaps/sdk/routing/RouteAltitudeData");
  static jmethodID const constructor = jni::GetConstructorID(env, dataClass, "([D[IIIDI)V");

  jsize const size = static_cast<jsize>(ei.GetSize());

  jdoubleArray jDistances = env->NewDoubleArray(size);
  CHECK(jDistances, ());
  jintArray jElevs = env->NewIntArray(size);
  CHECK(jElevs, ());

  jdouble * distances = env->GetDoubleArrayElements(jDistances, nullptr);
  jint * elevations = env->GetIntArrayElements(jElevs, nullptr);

  size_t i = 0;
  ei.ForEachPoint([&](double dist, geometry::Altitude alt)
  {
    distances[i] = dist;
    elevations[i] = static_cast<jint>(alt);
    ++i;
  });

  env->ReleaseDoubleArrayElements(jDistances, distances, 0);
  env->ReleaseIntArrayElements(jElevs, elevations, 0);

  auto const & section = data->m_followedSection;
  return env->NewObject(dataClass, constructor, jDistances, jElevs, static_cast<jint>(statistics.m_ascent),
                        static_cast<jint>(statistics.m_descent), section ? section->m_entryPoint : 0.0,
                        section ? static_cast<jint>(section->m_finishPoint) : -1);
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeRouteSetElevationActivePoint(JNIEnv * env, jclass,
                                                                                     jdouble distanceMeters,
                                                                                     jboolean keepInView)
{
  frm()->SetRouteElevationActivePoint(distanceMeters, keepInView);
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeRouteRemoveElevationActivePoint(JNIEnv * env, jclass)
{
  frm()->ResetRouteElevationActivePoint();
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeShowCountry(JNIEnv * env, jclass, jstring countryId,
                                                                    jboolean zoomToDownloadButton)
{
  g_framework->ShowNode(jni::ToNativeString(env, countryId), (bool)zoomToDownloadButton);
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeSetRoutingListener(JNIEnv * env, jclass, jobject listener)
{
  frm()->GetRoutingManager().SetRouteBuildingListener(
      [rf = jni::make_global_ref(listener)](routing::RouterResultCode e, storage::CountriesSet const & countries)
  { CallRoutingListener(rf, static_cast<int>(e), countries); });
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeSetRouteProgressListener(JNIEnv * env, jclass, jobject listener)
{
  frm()->GetRoutingManager().SetRouteProgressListener(
      std::bind(&CallRouteProgressListener, jni::make_global_ref(listener), std::placeholders::_1));
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeSetRoutingRecommendationListener(JNIEnv * env, jclass,
                                                                                         jobject listener)
{
  frm()->GetRoutingManager().SetRouteRecommendationListener(
      std::bind(&CallRouteRecommendationListener, jni::make_global_ref(listener), std::placeholders::_1));
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeSetTrackEntryTapListener(JNIEnv *, jclass, jobject listener)
{
  frm()->GetRoutingManager().SetTrackEntryTapListener(
      std::bind(&CallTrackEntryTapListener, jni::make_global_ref(listener)));
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeDeactivatePopup(JNIEnv * env, jclass)
{
  return static_cast<jboolean>(g_framework->DeactivatePopup());
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeDeactivateMapSelectionCircle(JNIEnv * env, jclass,
                                                                                     jboolean restoreViewport)
{
  return g_framework->DeactivateMapSelectionCircle(restoreViewport);
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeAddRoutePoint(JNIEnv * env, jclass, jstring title,
                                                                          jstring subtitle, jobject markType,
                                                                          jboolean isMyPosition, jdouble lat,
                                                                          jdouble lon, jboolean allowOptimization)
{
  auto data =
      MakeRouteMarkData(env, title, subtitle, routing_jni::GetRouteMarkType(env, markType), isMyPosition, lat, lon);

  bool const optimize = allowOptimization && routing::RoutingOptions::LoadRouteOptimizationFromSettings();
  return frm()->GetRoutingManager().AddRoutePoint(std::move(data), optimize);
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeContinueRouteToPoint(JNIEnv * env, jclass, jstring title,
                                                                                 jstring subtitle,
                                                                                 jboolean isMyPosition, jdouble lat,
                                                                                 jdouble lon)
{
  return frm()->GetRoutingManager().ContinueRouteToPoint(
      MakeRouteMarkData(env, title, subtitle, RouteMarkType::Finish, isMyPosition, lat, lon));
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeRemoveRoutePoints(JNIEnv * env, jclass)
{
  frm()->GetRoutingManager().RemoveRoutePoints();
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeReplaceRoutePoint(JNIEnv * env, jclass, jstring title,
                                                                          jstring subtitle, jobject markType,
                                                                          jint intermediateIndex, jboolean isMyPosition,
                                                                          jdouble lat, jdouble lon)
{
  auto const type = routing_jni::GetRouteMarkType(env, markType);
  auto data = MakeRouteMarkData(env, title, subtitle, type, isMyPosition, lat, lon);
  frm()->GetRoutingManager().ReplaceRoutePoint(type, static_cast<size_t>(intermediateIndex), std::move(data));
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeRemoveRoutePoint(JNIEnv * env, jclass, jobject markType,
                                                                         jint intermediateIndex)
{
  frm()->GetRoutingManager().RemoveRoutePoint(routing_jni::GetRouteMarkType(env, markType),
                                              static_cast<size_t>(intermediateIndex));
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeRemoveIntermediateRoutePoints(JNIEnv * env, jclass)
{
  frm()->GetRoutingManager().RemoveIntermediateRoutePoints();
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeOptimizeRoutePoints(JNIEnv * env, jclass)
{
  return frm()->GetRoutingManager().OptimizeRoutePoints();
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeCouldAddIntermediatePoint(JNIEnv * env, jclass)
{
  return frm()->GetRoutingManager().CouldAddIntermediatePoint();
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeIsRoutePointsLimitReached(JNIEnv * env, jclass)
{
  return frm()->GetRoutingManager().GetRoutePointsCount() >= RoutePointsLayout::kMaxRoutePointsCount;
}

JNIEXPORT jobjectArray Java_app_organicmaps_sdk_Framework_nativeGetRoutePoints(JNIEnv * env, jclass)
{
  return routing_jni::CreateRouteMarkDataArray(env, frm()->GetRoutingManager().GetRoutePoints());
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeMoveRoutePoint(JNIEnv * env, jclass, jint currentIndex,
                                                                       jint targetIndex)
{
  frm()->GetRoutingManager().MoveRoutePoint(currentIndex, targetIndex);
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeReverseRoutePoints(JNIEnv * env, jclass)
{
  return frm()->GetRoutingManager().ReverseRoutePoints();
}

JNIEXPORT jobject Java_app_organicmaps_sdk_Framework_nativeGetTransitRouteInfo(JNIEnv * env, jclass)
{
  return routing_jni::CreateTransitRouteInfo(env, frm()->GetRoutingManager().GetTransitRouteInfo());
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeReloadWorldMaps(JNIEnv * env, jclass)
{
  g_framework->ReloadWorldMaps();
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeIsDayTime(JNIEnv * env, jclass, jlong utcTimeSeconds,
                                                                      jdouble lat, jdouble lon)
{
  DayTimeType const dt = GetDayTime(static_cast<time_t>(utcTimeSeconds), lat, lon);
  return (dt == DayTimeType::Day || dt == DayTimeType::PolarDay);
}

JNIEXPORT jint Java_app_organicmaps_sdk_Framework_nativeGetDayTimeType(JNIEnv * env, jclass, jlong utcTimeSeconds,
                                                                       jdouble lat, jdouble lon)
{
  switch (GetDayTime(static_cast<time_t>(utcTimeSeconds), lat, lon))
  {
  case DayTimeType::Day: return 0;
  case DayTimeType::Night: return 1;
  case DayTimeType::PolarDay: return 2;
  case DayTimeType::PolarNight: return 3;
  }

  ASSERT(false, ());
  return 1;
}

JNIEXPORT jlong Java_app_organicmaps_sdk_Framework_nativeGetSunriseTime(JNIEnv * env, jclass, jlong utcTimeSeconds,
                                                                        jdouble lat, jdouble lon)
{
  return static_cast<jlong>(GetSunriseTime(static_cast<time_t>(utcTimeSeconds), lat, lon));
}

JNIEXPORT jlong Java_app_organicmaps_sdk_Framework_nativeGetSunsetTime(JNIEnv * env, jclass, jlong utcTimeSeconds,
                                                                       jdouble lat, jdouble lon)
{
  return static_cast<jlong>(GetSunsetTime(static_cast<time_t>(utcTimeSeconds), lat, lon));
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeSet3dMode(JNIEnv * env, jclass, jboolean allow,
                                                                  jboolean allowBuildings)
{
  bool const allow3d = static_cast<bool>(allow);
  bool const allow3dBuildings = static_cast<bool>(allowBuildings);

  g_framework->Save3dMode(allow3d, allow3dBuildings);
  g_framework->Set3dMode(allow3d, allow3dBuildings);
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeGet3dMode(JNIEnv * env, jclass, jobject result)
{
  bool enabled;
  bool buildings;
  g_framework->Get3dMode(enabled, buildings);

  static jclass const resultClass = env->GetObjectClass(result);

  static jfieldID const enabledField = env->GetFieldID(resultClass, "enabled", "Z");
  env->SetBooleanField(result, enabledField, enabled);

  static jfieldID const buildingsField = env->GetFieldID(resultClass, "buildings", "Z");
  env->SetBooleanField(result, buildingsField, buildings);
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeSetAutoZoomEnabled(JNIEnv * env, jclass, jboolean enabled)
{
  bool const autoZoomEnabled = static_cast<bool>(enabled);
  frm()->SaveAutoZoom(autoZoomEnabled);
  frm()->AllowAutoZoom(autoZoomEnabled);
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeSetTransitSchemeEnabled(JNIEnv * env, jclass, jboolean enabled)
{
  frm()->GetTransitManager().EnableTransitSchemeMode(static_cast<bool>(enabled));
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeIsTransitSchemeEnabled(JNIEnv * env, jclass)
{
  return static_cast<jboolean>(frm()->LoadTransitSchemeEnabled());
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeSetIsolinesLayerEnabled(JNIEnv * env, jclass, jboolean enabled)
{
  auto const isolinesEnabled = static_cast<bool>(enabled);
  frm()->SetIsolinesEnabled(isolinesEnabled);
  Framework::SaveIsolinesEnabled(isolinesEnabled);
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeIsIsolinesLayerEnabled(JNIEnv * env, jclass)
{
  return static_cast<jboolean>(Framework::LoadIsolinesEnabled());
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeSetOutdoorsLayerEnabled(JNIEnv * env, jclass, jboolean enabled)
{
  Framework::SaveOutdoorsEnabled(enabled);
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeIsOutdoorsLayerEnabled(JNIEnv * env, jclass)
{
  return static_cast<jboolean>(Framework::LoadOutdoorsEnabled());
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeSetHikingLayerEnabled(JNIEnv *, jclass, jboolean enabled)
{
  frm()->SetHikingEnabled(enabled);
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeIsHikingLayerEnabled(JNIEnv *, jclass)
{
  return static_cast<jboolean>(frm()->IsHikingEnabled());
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeSetCyclingLayerEnabled(JNIEnv *, jclass, jboolean enabled)
{
  frm()->SetCyclingEnabled(enabled);
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeIsCyclingLayerEnabled(JNIEnv *, jclass)
{
  return static_cast<jboolean>(frm()->IsCyclingEnabled());
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeNeedUpdateForRoutes(JNIEnv *, jclass)
{
  return frm()->NeedUpdateForRoutes();
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeSaveSettingSchemeEnabled(JNIEnv * env, jclass, jboolean enabled)
{
  frm()->SaveTransitSchemeEnabled(static_cast<bool>(enabled));
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeGetAutoZoomEnabled(JNIEnv *, jclass)
{
  return frm()->LoadAutoZoom();
}

// static void nativeZoomToPoint(double lat, double lon, int zoom, boolean animate);
JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeZoomToPoint(JNIEnv * env, jclass, jdouble lat, jdouble lon,
                                                                    jint zoom, jboolean animate)
{
  g_framework->Scale(m2::PointD(mercator::FromLatLon(lat, lon)), zoom, animate);
}

JNIEXPORT jobject Java_app_organicmaps_sdk_Framework_nativeDeleteBookmarkFromMapObject(JNIEnv * env, jclass)
{
  if (!frm()->HasPlacePageInfo())
    return nullptr;

  place_page::Info const & info = g_framework->GetPlacePageInfo();
  auto const bookmarkId = info.GetBookmarkId();
  frm()->GetBookmarkManager().GetEditSession().DeleteBookmark(bookmarkId);

  auto buildInfo = info.GetBuildInfo();
  buildInfo.m_match = place_page::BuildInfo::Match::FeatureOnly;
  buildInfo.m_userMarkId = kml::kInvalidMarkId;
  buildInfo.m_source = place_page::BuildInfo::Source::Other;
  frm()->UpdatePlacePageInfoForCurrentSelection(buildInfo);

  return CreateMapObject(env, g_framework->GetPlacePageInfo());
}

JNIEXPORT jstring Java_app_organicmaps_sdk_Framework_nativeGetPoiContactUrl(JNIEnv * env, jclass, jint id)
{
  auto const metaID = static_cast<osm::MapObject::MetadataID>(id);
  std::string_view const value = g_framework->GetPlacePageInfo().GetMetadata(metaID);
  if (osm::isSocialContactTag(metaID))
    return jni::ToJavaString(env, osm::socialContactToURL(metaID, value));
  return jni::ToJavaString(env, value);
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeIsDownloadedMapAtScreenCenter(JNIEnv *, jclass)
{
  ::Framework * fr = frm();
  return storage::IsPointCoveredByDownloadedMaps(fr->GetViewportCenter(), fr->GetStorage(), fr->GetCountryInfoGetter());
}

JNIEXPORT jstring Java_app_organicmaps_sdk_Framework_nativeGetActiveObjectFormattedCuisine(JNIEnv * env, jclass)
{
  if (!frm()->HasPlacePageInfo())
    return {};

  return jni::ToJavaString(env, g_framework->GetPlacePageInfo().FormatCuisines());
}

JNIEXPORT jobjectArray Java_app_organicmaps_sdk_Framework_nativeGetActiveObjectRoutes(JNIEnv * env, jclass)
{
  if (!frm()->HasPlacePageInfo())
    return nullptr;

  auto const & routes = g_framework->GetPlacePageInfo().GetRoutes();
  if (routes.empty())
    return nullptr;

  static jclass const routeInfoClass = jni::GetGlobalClassRef(env, "app/organicmaps/sdk/widget/placepage/RouteInfo");
  // RouteInfo(String ref, String from, String to, int type, int relId, int argbColor)
  static jmethodID const routeInfoCtor =
      jni::GetConstructorID(env, routeInfoClass, "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;III)V");

  auto const count = static_cast<jsize>(routes.size());
  jobjectArray const result = env->NewObjectArray(count, routeInfoClass, nullptr);
  for (jsize i = 0; i < count; ++i)
  {
    auto const & r = routes[i];
    jni::TScopedLocalRef ref(env, jni::ToJavaString(env, r.m_ref));
    jni::TScopedLocalRef from(env, jni::ToJavaString(env, r.m_from));
    jni::TScopedLocalRef to(env, jni::ToJavaString(env, r.m_to));
    // ARGB with alpha==0 (i.e. plain 0) signals "no color" — Java falls back to defaults.
    jni::TScopedLocalRef item(
        env, env->NewObject(routeInfoClass, routeInfoCtor, ref.get(), from.get(), to.get(), static_cast<jint>(r.m_type),
                            static_cast<jint>(r.m_relID), static_cast<jint>(r.m_color.GetARGB())));
    env->SetObjectArrayElement(result, i, item.get());
  }
  return result;
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeShowRouteTransit(JNIEnv *, jclass, jint relId)
{
  frm()->ShowRouteTransit(static_cast<uint32_t>(relId));
}

JNIEXPORT jstring Java_app_organicmaps_sdk_Framework_nativeGetActiveTransitRouteRef(JNIEnv * env, jclass)
{
  auto const ref = frm()->GetActiveTransitRouteRef();
  return ref.empty() ? nullptr : jni::ToJavaString(env, ref);
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeSetVisibleRect(JNIEnv * env, jclass, jint left, jint top,
                                                                       jint right, jint bottom)
{
  frm()->SetVisibleViewport(m2::RectD(left, top, right, bottom));
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeIsRouteFinished(JNIEnv * env, jclass)
{
  return frm()->GetRoutingManager().IsRouteFinished();
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeRunFirstLaunchAnimation(JNIEnv * env, jclass)
{
  frm()->RunFirstLaunchAnimation();
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeHasSavedRoutePoints(JNIEnv *, jclass)
{
  return frm()->GetRoutingManager().HasSavedRoutePoints();
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeLoadRoutePoints(JNIEnv *, jclass)
{
  return frm()->GetRoutingManager().LoadRoutePoints();
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeSaveRoutePoints(JNIEnv *, jclass)
{
  frm()->GetRoutingManager().SaveRoutePoints();
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeDeleteSavedRoutePoints(JNIEnv *, jclass)
{
  frm()->GetRoutingManager().DeleteSavedRoutePoints();
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeMakeCrash(JNIEnv * env, jclass type)
{
  CHECK(false, ("Diagnostic native crash!"));
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeSetPowerManagerFacility(JNIEnv *, jclass, jint facilityType,
                                                                                jboolean state)
{
  frm()->GetPowerManager().SetFacility(static_cast<power_management::Facility>(facilityType), static_cast<bool>(state));
}

JNIEXPORT jint Java_app_organicmaps_sdk_Framework_nativeGetPowerManagerScheme(JNIEnv *, jclass)
{
  return static_cast<jint>(frm()->GetPowerManager().GetScheme());
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeSetPowerManagerScheme(JNIEnv *, jclass, jint schemeType)
{
  frm()->GetPowerManager().SetScheme(static_cast<power_management::Scheme>(schemeType));
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeSetViewportCenter(JNIEnv *, jclass, jdouble lat, jdouble lon,
                                                                          jint zoom)
{
  // isAnim = true because of previous nativeSetChoosePositionMode animations.
  frm()->SetViewportCenter(mercator::FromLatLon(lat, lon), static_cast<int>(zoom), true /* isAnim */);
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeStopLocationFollow(JNIEnv *, jclass)
{
  frm()->StopLocationFollow();
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeSetSearchViewport(JNIEnv *, jclass, jdouble lat, jdouble lon,
                                                                          jint zoom)
{
  auto const center = mercator::FromLatLon(static_cast<double>(lat), static_cast<double>(lon));
  auto const rect = df::GetRectForDrawScale(static_cast<int>(zoom), center);
  frm()->GetSearchAPI().OnViewportChanged(rect);
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeHasPlacePageInfo(JNIEnv *, jclass)
{
  return static_cast<jboolean>(frm()->HasPlacePageInfo());
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeMemoryWarning(JNIEnv *, jclass)
{
  return frm()->MemoryWarning();
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeShouldShowProducts(JNIEnv * env, jclass)
{
  return frm()->ShouldShowProducts();
}

JNIEXPORT jobject Java_app_organicmaps_sdk_Framework_nativeGetProductsConfiguration(JNIEnv * env, jclass)
{
  auto const config = frm()->GetProductsConfiguration();
  if (!config)
    return nullptr;

  static jclass const productClass = jni::GetGlobalClassRef(env, "app/organicmaps/sdk/products/Product");
  static jmethodID const productConstructor =
      jni::GetConstructorID(env, productClass, "(Ljava/lang/String;Ljava/lang/String;)V");

  jobjectArray products = jni::ToJavaArray(env, productClass, config->products,
                                           [](JNIEnv * env, products::ProductsConfig::Product const & product)
  {
    jni::TScopedLocalRef const title(env, jni::ToJavaString(env, product.title));
    jni::TScopedLocalRef const link(env, jni::ToJavaString(env, product.link));

    return env->NewObject(productClass, productConstructor, title.get(), link.get());
  });

  static jclass const productsConfigClass = jni::GetGlobalClassRef(env, "app/organicmaps/sdk/products/ProductsConfig");
  static jmethodID const productsConfigConstructor =
      jni::GetConstructorID(env, productsConfigClass, "(Ljava/lang/String;[Lapp/organicmaps/sdk/products/Product;)V");

  jni::TScopedLocalRef const placePagePrompt(
      env, jni::ToJavaString(env, config->placePagePrompt ? *config->placePagePrompt : ""));
  return env->NewObject(productsConfigClass, productsConfigConstructor, placePagePrompt.get(), products);
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeDidCloseProductsPopup(JNIEnv * env, jclass, jstring reason)
{
  frm()->DidCloseProductsPopup(frm()->FromString(jni::ToNativeString(env, reason)));
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeDidSelectProduct(JNIEnv * env, jclass, jstring title,
                                                                         jstring link)
{
  products::ProductsConfig::Product product(jni::ToNativeString(env, title), jni::ToNativeString(env, link));

  frm()->DidSelectProduct(product);
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeSetBookmarksTextPlacement(JNIEnv *, jclass, jint enumIndex)
{
  ASSERT_GREATER_OR_EQUAL(enumIndex, 0, ());
  ASSERT_LESS(enumIndex, std::to_underlying(settings::Placement::Count), ());
  frm()->SetBookmarksTextPlacement(settings::Placement{enumIndex});
}

JNIEXPORT jint Java_app_organicmaps_sdk_Framework_nativeGetBookmarksTextPlacement(JNIEnv *, jclass)
{
  return std::to_underlying(Framework::GetBookmarksTextPlacement());
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeSetShowDownloadedRegions(JNIEnv *, jclass, jboolean show)
{
  frm()->SetShowDownloadedRegions(static_cast<bool>(show));
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeIsShowDownloadedRegions(JNIEnv *, jclass)
{
  return static_cast<jboolean>(frm()->IsShowDownloadedRegions());
}

JNIEXPORT jboolean Java_app_organicmaps_sdk_Framework_nativeCanShowCrowdfundingPromo(JNIEnv *, jclass)
{
  return static_cast<jboolean>(frm()->CanShowCrowdfundingPromo());
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeDidShowDonationPage(JNIEnv *, jclass)
{
  frm()->DidShowDonationPage();
}

JNIEXPORT void Java_app_organicmaps_sdk_Framework_nativeResetDonations(JNIEnv *, jclass)
{
  frm()->ResetDonations();
}
}  // extern "C"

namespace
{
JNINativeMethod const frameworkMethods[] = {
    {"nativeGetRouteFollowingInfo", "()Lapp/organicmaps/sdk/routing/RoutingInfo;",
     reinterpret_cast<void *>(&Java_app_organicmaps_sdk_Framework_nativeGetRouteFollowingInfo)},
};
}

namespace android::framework
{
jint RegisterNativeMethods(JNIEnv * env)
{
  jclass clazz = env->FindClass("app/organicmaps/sdk/Framework");
  if (clazz == nullptr)
    return JNI_ERR;

  return env->RegisterNatives(clazz, frameworkMethods, std::size(frameworkMethods));
}
}  // namespace android::framework
