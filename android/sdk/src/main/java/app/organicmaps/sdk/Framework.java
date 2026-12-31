package app.organicmaps.sdk;

import androidx.annotation.IntDef;
import androidx.annotation.Keep;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.annotation.Size;
import androidx.annotation.UiThread;

import java.lang.annotation.Retention;
import java.lang.annotation.RetentionPolicy;
import java.text.ParseException;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Date;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

import app.organicmaps.sdk.api.ParsedRoutingData;
import app.organicmaps.sdk.api.ParsedSearchRequest;
import app.organicmaps.sdk.api.RequestType;
import app.organicmaps.sdk.bookmarks.data.DistanceAndAzimut;
import app.organicmaps.sdk.bookmarks.data.MapObject;
import app.organicmaps.sdk.location.LatLon;
import app.organicmaps.sdk.products.ProductsConfig;
import app.organicmaps.sdk.routing.DistanceMatrixProgressListener;
import app.organicmaps.sdk.routing.DistanceMatrixResult;
import app.organicmaps.sdk.routing.FollowTrackResult;
import app.organicmaps.sdk.routing.FollowedTrackInfo;
import app.organicmaps.sdk.routing.JunctionInfo;
import app.organicmaps.sdk.routing.RoadLegsCancelChecker;
import app.organicmaps.sdk.routing.RoadLegsResult;
import app.organicmaps.sdk.routing.RoadPathResult;
import app.organicmaps.sdk.routing.RouteMarkData;
import app.organicmaps.sdk.routing.RouteMarkType;
import app.organicmaps.sdk.routing.RoutingInfo;
import app.organicmaps.sdk.routing.RoutingListener;
import app.organicmaps.sdk.routing.RoutingProgressListener;
import app.organicmaps.sdk.routing.RoutingRecommendationListener;
import app.organicmaps.sdk.routing.TransitRouteInfo;
import app.organicmaps.sdk.settings.SpeedCameraMode;
import app.organicmaps.sdk.widget.placepage.CoordinatesFormatEntry;
import app.organicmaps.sdk.widget.placepage.RouteInfo;
import dalvik.annotation.optimization.FastNative;

/**
 * Low-level JNI access to the process-wide native framework.
 * Call on the main thread after {@link OrganicMaps#init} reports map-loading completion, unless a method states
 * otherwise. Prefer feature managers such as {@link app.organicmaps.sdk.routing.RoutingController} and
 * {@link app.organicmaps.sdk.search.SearchEngine}, which also keep their Java state synchronized with the core.
 */
public class Framework
{
  @Retention(RetentionPolicy.SOURCE)
  @IntDef({DAY_TIME_TYPE_DAY, DAY_TIME_TYPE_NIGHT, DAY_TIME_TYPE_POLAR_DAY, DAY_TIME_TYPE_POLAR_NIGHT})
  public @interface DayTimeType
  {}

  public static final int DAY_TIME_TYPE_DAY = 0;
  public static final int DAY_TIME_TYPE_NIGHT = 1;
  public static final int DAY_TIME_TYPE_POLAR_DAY = 2;
  public static final int DAY_TIME_TYPE_POLAR_NIGHT = 3;

  @Retention(RetentionPolicy.SOURCE)
  @IntDef({SpeedLimitSignType.VIENNA, SpeedLimitSignType.MUTCD})
  public @interface SpeedLimitSignType
  {
    // Keep in sync with feature::RegionData::SpeedLimitSignType.
    int VIENNA = 0;
    int MUTCD = 1;
  }

  // Used by JNI.
  @Keep
  @SuppressWarnings("unused")
  public static class Params3dMode
  {
    public boolean enabled;
    public boolean buildings;
  }

  // Single-threaded daemon executor for asynchronous, ordered, non-blocking distance matrix progress callbacks.
  private static final ExecutorService sDistanceMatrixProgressExecutor =
      Executors.newSingleThreadExecutor(runnable -> {
        final Thread thread = new Thread(runnable, "DistanceMatrixProgress");
        thread.setDaemon(true);
        return thread;
      });

  // this class is just bridge between Java and C++ worlds, we must not create it
  private Framework() {}

  // The plain body, HTML body and subject basis produced by the core share::Build. Used by JNI.
  @Keep
  @SuppressWarnings("unused")
  public static final class ShareData
  {
    @NonNull
    public final String mText;
    @NonNull
    public final String mHtml;
    /// Place name, else address, else empty. Platforms build the localized email subject from it.
    @NonNull
    public final String mSubjectBasis;
    public final boolean mIsMyPosition;

    private ShareData(@NonNull String text, @NonNull String html, @NonNull String subjectBasis, boolean isMyPosition)
    {
      mText = text;
      mHtml = html;
      mSubjectBasis = subjectBasis;
      mIsMyPosition = isMyPosition;
    }
  }

  public static void setSpeedCamerasMode(@NonNull SpeedCameraMode mode)
  {
    nativeSetSpeedCamManagerMode(mode.ordinal());
  }

  public static native void nativeRestoreDownloadQueue();

  public static native void nativeShowTrackRect(long track);

  public static native void nativeShowAreaRect(long areaId);

  public static native int nativeGetDrawScale();

  /**
   * Returns the current map rotation angle in radians ({@code 0.0} for North-up).
   */
  public static native double nativeGetMapAngle();

  public static native void nativePokeSearchInViewport();

  @Size(2)
  public static native double[] nativeGetScreenRectCenter();

  public static native DistanceAndAzimut nativeGetDistanceAndAzimuth(double dstMerX, double dstMerY, double srcLat,
                                                                     double srcLon, double north);

  public static native DistanceAndAzimut nativeGetDistanceAndAzimuthFromLatLon(double dstLat, double dstLon,
                                                                               double srcLat, double srcLon,
                                                                               double north);

  // Stable id of place_page::CoordinatesFormat::LatLonDecimal - the always-available default format.
  // Keep in sync with the C++ enum in libs/map/place_page_info.hpp.
  public static final int COORDINATES_FORMAT_DECIMAL = 1;

  // Bare coordinate value ("SW 7400 4210") for the given stable format id (see place_page::CoordinatesFormat).
  // Returns null if the format is unavailable at this location; used for the route point titles (decimal).
  public static native String nativeFormatLatLon(double lat, double lon, int formatId);

  // The formats available at this location, in display order, each with its labelled display string and
  // bare value. Resolves the region once, so the place page renders, cycles and copies from a single
  // call. Never empty: the decimal formats apply everywhere.
  @NonNull
  @Size(min = 1)
  public static native CoordinatesFormatEntry[] nativeGetCoordinateFormats(double lat, double lon);

  public static native String nativeFormatAltitude(double alt);

  public static native String nativeFormatSpeed(double speed);

  public static native String nativeGetGeoUri(double lat, double lon, double zoomLevel, String name);

  // Built by the core share::Build. Requires an open place page.
  @NonNull
  public static native ShareData nativeGetShareData();
  @NonNull
  public static native ShareData nativeGetShareDataForMyPosition(double lat, double lon);
  @NonNull
  public static native ShareData nativeGetShareDataForBookmark(long bookmarkId);

  /** Returns the best available offline address at a WGS84 latitude and longitude in degrees. */
  public static native String nativeGetAddress(double lat, double lon);

  /** Replaces the process-wide map-selection listener; remove it when its host ends. */
  public static native void nativePlacePageActivationListener(@NonNull PlacePageActivationListener listener);

  /** Removes the supplied map-selection listener. */
  public static native void nativeRemovePlacePageActivationListener(@NonNull PlacePageActivationListener listener);

  //  @UiThread
  //  public static native String nativeGetOutdatedCountriesString();
  //
  //  @UiThread
  //  @NonNull
  //  public static native String[] nativeGetOutdatedCountries();
  //
  //  @UiThread
  //  @DoAfterUpdate
  //  public static native int nativeToDoAfterUpdate();
  //
  //  public static native boolean nativeIsDataVersionChanged();
  //
  //  public static native void nativeUpdateSavedDataVersion();

  private static native long nativeGetDataVersion();

  public static Date getDataVersion()
  {
    long dataVersion = nativeGetDataVersion();
    final SimpleDateFormat format = new SimpleDateFormat("yyMMdd", Locale.ENGLISH);
    try
    {
      return format.parse(String.valueOf(dataVersion));
    }
    catch (ParseException e)
    {
      throw new AssertionError("Invalid data version code: " + dataVersion);
    }
  }

  public static native void nativeClearApiPoints();

  @NonNull
  public static native @RequestType int nativeParseAndSetApiUrl(String url);
  public static native ParsedRoutingData nativeGetParsedRoutingData();

  // Custom raster background tiles (Settings -> Background Map tiles).
  public static native void nativeSetBackgroundTiles(boolean enabled, @NonNull String url, int cacheSizeMB,
                                                     int areaOpacityPct);
  // Flips only the on/off flag, keeping the configured URL / cache size / area opacity.
  public static native void nativeSetBackgroundTilesEnabled(boolean enabled);
  @NonNull
  public static native String nativeGetBackgroundTilesUrl();
  // Basic check: http(s):// scheme + host + literal {z}/{x}/{y} placeholders.
  public static native boolean nativeIsWellFormedBackgroundTilesUrl(@NonNull String url);
  public static native int nativeGetBackgroundTilesCacheSizeMB();
  public static native boolean nativeIsBackgroundTilesEnabled();
  public static native int nativeGetBackgroundTilesAreaOpacity();
  public static native ParsedSearchRequest nativeGetParsedSearchRequest();
  public static native @Nullable String nativeGetParsedAppName();
  public static native @Nullable String nativeGetParsedOAuth2Code();
  @Nullable
  @Size(2)
  public static native double[] nativeGetParsedCenterLatLon();
  public static native @Nullable String nativeGetParsedBackUrl();

  /**
   * Clears the current map selection. Returns {@code true} only when restoring a previous transit-route selection;
   * ordinary deactivation returns {@code false}.
   */
  public static native boolean nativeDeactivatePopup();
  public static native void nativeDeactivateMapSelectionCircle(boolean restoreViewport);

  public static native String nativeGetDataFileExt();

  public static native String[] nativeGetMovableFilesExts();

  public static native String[] nativeGetBookmarksFilesExts();

  public static native String nativeGetBookmarkDir();

  public static native String nativeGetSettingsDir();

  public static native String nativeGetWritableDir();

  public static native void nativeChangeWritableDir(String newPath);

  // Routing.
  public static native boolean nativeIsRoutingActive();

  public static native boolean nativeIsRoutingFollowing();

  public static native boolean nativeIsRouteBuilt();

  public static native boolean nativeIsRouteBuilding();

  public static native void nativeCloseRouting();

  public static native void nativeBuildRoute();

  public static native void nativeFollowRoute();

  public static native void nativeDisableFollowing();

  /**
   * Captures the selected track section and starts its asynchronous preview build.
   * The outcome arrives through the standard routing listener; navigation starts separately.
   *
   * @return a {@link FollowTrackResult} ordinal.
   */
  public static native int nativeNavigateTrack(long trackId);

  /** Explicitly returns a followed track to planning using its captured entry/profile/direction. */
  public static native int nativeResetFollowedTrackToPlanning();

  /** Moves the entry along the source, keeping the current direction whenever geometry remains. */
  public static native int nativeUpdateFollowedTrackEntryAt(double distanceMeters);

  /** Reverses the track preview; returns a FollowTrackResult ordinal. */
  public static native int nativeReverseFollowedTrack();

  /**
   * Switches this track preview's profile without changing the persisted default.
   *
   * @param routerType a {@link Router#getType()} value.
   * @return a {@link FollowTrackResult} ordinal.
   */
  public static native int nativeSetFollowTrackProfile(int routerType);

  public static native boolean nativeIsFollowingTrack();

  /**
   * Requests navigation of the followed track, completing any approach refresh before native following begins.
   * Requires {@link #nativeIsFollowingTrack()}.
   *
   * @return whether following has started or waits for a build; {@code false} when the core refuses, e.g. without a
   *         GPS fix.
   */
  public static native boolean nativeStartFollowedTrack();

  /** @return {@code null} when no track is being followed. */
  @Nullable
  public static native FollowedTrackInfo nativeGetFollowedTrackInfo();

  /**
   * The router type to present and gate on: while following a track it is the follow profile
   * (never Transit/Ruler), otherwise the current router type. Encoded like Router.nativeGet().
   */
  public static native int nativeGetRenderRouterType();

  /** Returns a JNI-created snapshot of current route guidance, or {@code null} when unavailable. */
  @FastNative
  @Nullable
  public static native RoutingInfo nativeGetRouteFollowingInfo();

  /// Returns Vienna when the region's map or its sign-type metadata is unavailable.
  public static native @SpeedLimitSignType int nativeGetSpeedLimitSignType(double lat, double lon);

  @Nullable
  /// @param[in] maxDistM Max distance between points in meters.
  public static native JunctionInfo[] nativeGetRouteJunctionPoints(double maxDistM);

  @Nullable
  public static native Object[] nativeCalculateRoadDistanceMatrix(
      @NonNull double[] lats, @NonNull double[] lons);

  @Nullable
  public static native Object[] nativeCalculateRoadDistanceMatrixWithProgress(
      @NonNull double[] lats,
      @NonNull double[] lons,
      @Nullable DistanceMatrixProgressListener progressListener);

  @Nullable
  public static native Object[] nativeCalculateGeodesicDistanceMatrix(
      @NonNull double[] lats, @NonNull double[] lons, double speedKmph);

  /**
   * Calculates a road network distance matrix (distances in meters, durations in seconds) using .mwm map files.
   * Does NOT perform automatic fallback to geodesic distance.
   * If routing fails for any pair (e.g. missing .mwm map data), returns a result with isComplete = false.
   *
   * @param stops Stop points (latitude/longitude coordinates).
   * @return DistanceMatrixResult containing 2D arrays of distances and durations, with isComplete = true if successful.
   */
  @Nullable
  public static DistanceMatrixResult calculateRoadDistanceMatrix(@NonNull LatLon[] stops)
  {
    return calculateRoadDistanceMatrix(stops, null);
  }

  /**
   * Calculates a road network distance matrix (distances in meters, durations in seconds) using .mwm map files,
   * notifying {@code progressListener} asynchronously after each calculated matrix entry.
   * Does NOT perform automatic fallback to geodesic distance.
   * If routing fails for any pair (e.g. missing .mwm map data), returns a result with isComplete = false.
   * <p>
   * Progress callbacks are dispatched asynchronously on a dedicated single-threaded background executor in
   * strict calculation order so that listener work never blocks calculation of subsequent matrix entries.
   *
   * @param stops            Stop points (latitude/longitude coordinates).
   * @param progressListener Optional listener notified after each calculated off-diagonal matrix entry.
   * @return DistanceMatrixResult containing 2D arrays of distances and durations, with isComplete = true if successful.
   */
  @Nullable
  public static DistanceMatrixResult calculateRoadDistanceMatrix(
      @NonNull LatLon[] stops,
      @Nullable DistanceMatrixProgressListener progressListener)
  {
    final double[] lats = new double[stops.length];
    final double[] lons = new double[stops.length];
    for (int i = 0; i < stops.length; i++)
    {
      lats[i] = stops[i].lat();
      lons[i] = stops[i].lon();
    }
    final DistanceMatrixProgressListener nonBlockingListener = progressListener == null
        ? null
        : (completedEntries, totalEntries) -> sDistanceMatrixProgressExecutor.execute(
            () -> progressListener.onProgress(completedEntries, totalEntries));
    final Object[] raw = nativeCalculateRoadDistanceMatrixWithProgress(lats, lons, nonBlockingListener);
    if (raw == null || raw.length < 3)
      return null;
    return new DistanceMatrixResult(
        (double[][]) raw[0],
        (double[][]) raw[1],
        (Boolean) raw[2]
    );
  }

  /**
   * Calculates a geodesic (great-circle Earth) distance matrix for a set of stop points.
   * Can be explicitly called if calculateRoadDistanceMatrix fails or map data is missing.
   *
   * @param stops Stop points (latitude/longitude coordinates).
   * @param speedKmph Average speed in km/h for duration calculation (e.g. 50.0).
   * @return DistanceMatrixResult containing 2D arrays of distances and durations with isComplete = true.
   */
  @Nullable
  public static app.organicmaps.sdk.routing.DistanceMatrixResult calculateGeodesicDistanceMatrix(
      @NonNull LatLon[] stops, double speedKmph)
  {
    final double[] lats = new double[stops.length];
    final double[] lons = new double[stops.length];
    for (int i = 0; i < stops.length; i++)
    {
      lats[i] = stops[i].lat();
      lons[i] = stops[i].lon();
    }
    final Object[] raw = nativeCalculateGeodesicDistanceMatrix(lats, lons, speedKmph);
    if (raw == null || raw.length < 3)
      return null;
    return new app.organicmaps.sdk.routing.DistanceMatrixResult(
        (double[][]) raw[0],
        (double[][]) raw[1],
        (Boolean) raw[2]
    );
  }

  @Nullable
  public static native Object[] nativeCalculateRoadPath(
      @NonNull double[] lats, @NonNull double[] lons);

  /**
   * Calculates the offline road path (total distance in meters and per-leg road polylines)
   * along the ordered sequence of stops ({@code stops[0] -> stops[1] -> ... -> stops[n-1]})
   * without mutating active routing state.
   * Consecutive stops at identical coordinates contribute {@code 0.0} meters and an empty leg polyline.
   *
   * @param stops Ordered stop coordinates (latitude/longitude).
   * @return {@link RoadPathResult} with {@code isComplete = true} if all legs routed successfully,
   *         or {@code isComplete = false} if any leg failed; {@code null} if the native framework is unavailable.
   */
  @Nullable
  public static RoadPathResult calculateRoadPath(@NonNull LatLon[] stops)
  {
    if (stops.length < 2)
      return new RoadPathResult(0.0, Collections.emptyList(), true);
    final double[] lats = new double[stops.length];
    final double[] lons = new double[stops.length];
    for (int i = 0; i < stops.length; i++)
    {
      lats[i] = stops[i].lat();
      lons[i] = stops[i].lon();
    }
    final Object[] raw = nativeCalculateRoadPath(lats, lons);
    if (raw == null || raw.length < 4)
      return null;
    final double totalDistanceMeters = (Double) raw[0];
    final double[][] legLats = (double[][]) raw[1];
    final double[][] legLons = (double[][]) raw[2];
    final boolean isComplete = (Boolean) raw[3];
    final int legCount = Math.min(legLats.length, legLons.length);
    final List<List<LatLon>> legs = new ArrayList<>(legCount);
    for (int legIdx = 0; legIdx < legCount; legIdx++)
    {
      final double[] ptLats = legLats[legIdx];
      final double[] ptLons = legLons[legIdx];
      final int ptCount = Math.min(ptLats.length, ptLons.length);
      final List<LatLon> legPoints = new ArrayList<>(ptCount);
      for (int ptIdx = 0; ptIdx < ptCount; ptIdx++)
        legPoints.add(new LatLon(ptLats[ptIdx], ptLons[ptIdx]));
      legs.add(legPoints);
    }
    return new RoadPathResult(totalDistanceMeters, legs, isComplete);
  }

  public static native double nativeCalculateRoadPathDistanceMeters(
      @NonNull double[] lats, @NonNull double[] lons);

  /**
   * Calculates the total offline road distance in meters along the ordered sequence of stops
   * ({@code stops[0] -> stops[1] -> ... -> stops[n-1]}) without mutating active routing state.
   * Consecutive stops at identical coordinates contribute {@code 0.0} meters.
   *
   * @param stops Ordered stop coordinates (latitude/longitude).
   * @return Total road distance in meters, {@code 0.0} when fewer than 2 stops are provided,
   *         or a negative value if any leg cannot be routed.
   */
  public static double calculateRoadPathDistanceMeters(@NonNull LatLon[] stops)
  {
    if (stops.length < 2)
      return 0.0;
    final double[] lats = new double[stops.length];
    final double[] lons = new double[stops.length];
    for (int i = 0; i < stops.length; i++)
    {
      lats[i] = stops[i].lat();
      lons[i] = stops[i].lon();
    }
    return nativeCalculateRoadPathDistanceMeters(lats, lons);
  }

  @Nullable
  public static native Object[] nativeCalculateRoadLegs(
      @NonNull double[] fromLats,
      @NonNull double[] fromLons,
      @NonNull double[] toLats,
      @NonNull double[] toLons,
      boolean includePolylines,
      @Nullable DistanceMatrixProgressListener progressListener,
      @Nullable RoadLegsCancelChecker cancelChecker);

  /**
   * Calculates offline road distances, durations, and optional polylines for an arbitrary batch of
   * directed coordinate pairs ({@code fromStops[i] -> toStops[i]}) while reusing a single native router
   * instance and without mutating active routing state.
   */
  @Nullable
  public static RoadLegsResult calculateRoadLegs(
      @NonNull LatLon[] fromStops,
      @NonNull LatLon[] toStops,
      boolean includePolylines)
  {
    return calculateRoadLegs(fromStops, toStops, includePolylines, null, null);
  }

  /**
   * Calculates offline road distances, durations, and optional polylines for an arbitrary batch of
   * directed coordinate pairs ({@code fromStops[i] -> toStops[i]}) while reusing a single native router
   * instance and without mutating active routing state.
   *
   * @param fromStops        Origin coordinates.
   * @param toStops          Destination coordinates (must have the same length as {@code fromStops}).
   * @param includePolylines Whether to return per-leg road polylines in {@link RoadLegsResult#legPolylines}.
   * @param progressListener Optional listener notified asynchronously after each calculated leg.
   * @param cancelChecker    Optional callback polled natively before each leg to abort early.
   * @return {@link RoadLegsResult}, or {@code null} if the native framework is unavailable.
   */
  @Nullable
  public static RoadLegsResult calculateRoadLegs(
      @NonNull LatLon[] fromStops,
      @NonNull LatLon[] toStops,
      boolean includePolylines,
      @Nullable DistanceMatrixProgressListener progressListener,
      @Nullable RoadLegsCancelChecker cancelChecker)
  {
    if (fromStops.length != toStops.length)
      throw new IllegalArgumentException(
          "fromStops.length (" + fromStops.length + ") != toStops.length (" + toStops.length + ")");
    final int pairCount = fromStops.length;
    if (pairCount == 0)
      return new RoadLegsResult(new double[0], new double[0], Collections.emptyList(), true);

    final double[] fromLats = new double[pairCount];
    final double[] fromLons = new double[pairCount];
    final double[] toLats = new double[pairCount];
    final double[] toLons = new double[pairCount];
    for (int i = 0; i < pairCount; i++)
    {
      fromLats[i] = fromStops[i].lat();
      fromLons[i] = fromStops[i].lon();
      toLats[i] = toStops[i].lat();
      toLons[i] = toStops[i].lon();
    }

    final DistanceMatrixProgressListener nonBlockingListener = progressListener == null
        ? null
        : (completedEntries, totalEntries) -> sDistanceMatrixProgressExecutor.execute(
            () -> progressListener.onProgress(completedEntries, totalEntries));

    final Object[] raw = nativeCalculateRoadLegs(
        fromLats, fromLons, toLats, toLons, includePolylines, nonBlockingListener, cancelChecker);
    if (raw == null || raw.length < 5)
      return null;

    final double[] distances = (double[]) raw[0];
    final double[] durations = (double[]) raw[1];
    final double[][] legLats = (double[][]) raw[2];
    final double[][] legLons = (double[][]) raw[3];
    final boolean isComplete = (Boolean) raw[4];

    final List<List<LatLon>> legs;
    if (includePolylines && legLats != null && legLons != null)
    {
      final int legCount = Math.min(legLats.length, legLons.length);
      legs = new ArrayList<>(legCount);
      for (int legIdx = 0; legIdx < legCount; legIdx++)
      {
        final double[] ptLats = legLats[legIdx];
        final double[] ptLons = legLons[legIdx];
        final int ptCount = Math.min(ptLats.length, ptLons.length);
        final List<LatLon> legPoints = new ArrayList<>(ptCount);
        for (int ptIdx = 0; ptIdx < ptCount; ptIdx++)
          legPoints.add(new LatLon(ptLats[ptIdx], ptLons[ptIdx]));
        legs.add(legPoints);
      }
    }
    else
    {
      legs = Collections.emptyList();
    }

    return new RoadLegsResult(distances, durations, legs, isComplete);
  }

  @UiThread
  public static native void nativeSetCustomPins(
      @NonNull double[] lats,
      @NonNull double[] lons,
      @NonNull String[] titles,
      @NonNull String[] subtitles,
      @NonNull String[] badgeTexts,
      @NonNull int[] styles,
      @NonNull int[] fillColors,
      @NonNull int[] outlineColors,
      @NonNull int[] badgeTextColors);

  @UiThread
  public static native void nativeClearCustomPins();

  /**
   * Replaces all non-persistent custom pins currently rendered on the map.
   * Custom pins live in an independent overlay layer and survive routing/navigation state changes.
   *
   * @param pins Ordered pins to display on the map. Passing an empty array clears all custom pins.
   */
  @UiThread
  public static void setCustomPins(@NonNull MapPin[] pins)
  {
    if (pins.length == 0)
    {
      nativeClearCustomPins();
      return;
    }
    final int count = pins.length;
    final double[] lats = new double[count];
    final double[] lons = new double[count];
    final String[] titles = new String[count];
    final String[] subtitles = new String[count];
    final String[] badgeTexts = new String[count];
    final int[] styles = new int[count];
    final int[] fillColors = new int[count];
    final int[] outlineColors = new int[count];
    final int[] badgeTextColors = new int[count];
    for (int i = 0; i < count; i++)
    {
      final MapPin pin = pins[i];
      lats[i] = pin.getLat();
      lons[i] = pin.getLon();
      titles[i] = pin.getTitle();
      subtitles[i] = pin.getSubtitle();
      badgeTexts[i] = pin.getBadgeText();
      styles[i] = pin.getStyle();
      fillColors[i] = pin.getFillColorArgb();
      outlineColors[i] = pin.getOutlineColorArgb();
      badgeTextColors[i] = pin.getBadgeTextColorArgb();
    }
    nativeSetCustomPins(lats, lons, titles, subtitles, badgeTexts,
                        styles, fillColors, outlineColors, badgeTextColors);
  }

  /**
   * Removes all non-persistent custom pins from the map.
   */
  @UiThread
  public static void clearCustomPins()
  {
    nativeClearCustomPins();
  }

  @UiThread
  public static native void nativeSetCustomPinClickListener(@Nullable CustomPinClickListener listener);

  /**
   * Registers or clears the listener notified when the user taps a custom pin created with
   * {@link #setCustomPins(MapPin[])}. Pass {@code null} to remove the listener and restore
   * display-only pass-through behavior for custom pins.
   *
   * @param listener Listener to notify on the UI thread, or {@code null} to unregister.
   */
  @UiThread
  public static void setCustomPinClickListener(@Nullable CustomPinClickListener listener)
  {
    nativeSetCustomPinClickListener(listener);
  }

  @UiThread
  public static native void nativeSetCustomPolylines(
      @NonNull double[][] polylineLats,
      @NonNull double[][] polylineLons,
      @NonNull int[] colors,
      @NonNull float[] widths,
      @NonNull int[] outlineColors,
      @NonNull float[] outlineWidths);

  @UiThread
  public static native void nativeClearCustomPolylines();

  /**
   * Replaces all non-persistent custom polylines currently rendered on the map.
   * Custom polylines live in an independent overlay layer, are non-selectable,
   * and survive routing/navigation state changes.
   *
   * @param polylines Polylines to display on the map. Passing an empty array clears all custom polylines.
   */
  @UiThread
  public static void setCustomPolylines(@NonNull MapPolyline[] polylines)
  {
    if (polylines.length == 0)
    {
      nativeClearCustomPolylines();
      return;
    }
    final int count = polylines.length;
    final double[][] polylineLats = new double[count][];
    final double[][] polylineLons = new double[count][];
    final int[] colors = new int[count];
    final float[] widths = new float[count];
    final int[] outlineColors = new int[count];
    final float[] outlineWidths = new float[count];
    for (int i = 0; i < count; i++)
    {
      final MapPolyline polyline = polylines[i];
      final List<LatLon> points = polyline.getPoints();
      final int ptCount = points.size();
      final double[] lats = new double[ptCount];
      final double[] lons = new double[ptCount];
      for (int p = 0; p < ptCount; p++)
      {
        final LatLon pt = points.get(p);
        lats[p] = pt.lat();
        lons[p] = pt.lon();
      }
      polylineLats[i] = lats;
      polylineLons[i] = lons;
      colors[i] = polyline.getColorArgb();
      widths[i] = polyline.getWidthDp();
      outlineColors[i] = polyline.getOutlineColorArgb();
      outlineWidths[i] = polyline.getOutlineWidthDp();
    }
    nativeSetCustomPolylines(polylineLats, polylineLons, colors, widths, outlineColors, outlineWidths);
  }

  /**
   * Removes all non-persistent custom polylines from the map.
   */
  @UiThread
  public static void clearCustomPolylines()
  {
    nativeClearCustomPolylines();
  }

  /**
   * The elevation profile of the current route. A track preview charts the whole followed track instead, so its
   * distances, including the ones passed to {@link #nativeRouteSetElevationActivePoint}, count from the track start.
   */
  @Nullable
  public static native app.organicmaps.sdk.routing.RouteAltitudeData nativeGetRouteAltitudeData();

  /**
   * Marks the route point at the given distance on the map. Ignored while a place page is open: it owns the selection.
   *
   * @param keepInView Scroll the map to the point even when it is out of view, for chart drags. Restores pass false:
   *                   they can come before a queued camera move to the route.
   */
  public static native void nativeRouteSetElevationActivePoint(double distanceMeters, boolean keepInView);

  /** Removes the route point marker from the map; the selection of an open place page stays. */
  public static native void nativeRouteRemoveElevationActivePoint();

  // When an end user is going to a turn he gets sound turn instructions.
  // If C++ part wants the client to pronounce an instruction nativeGenerateTurnNotifications returns
  // an array of one of more strings. C++ part assumes that all these strings shall be pronounced by the client's TTS.
  // For example if C++ part wants the client to pronounce "Make a right turn." this method returns
  // an array with one string "Make a right turn.". The next call of the method returns nothing.
  // nativeGenerateTurnNotifications shall be called by the client when a new position is available.
  @Nullable
  public static native String[] nativeGenerateNotifications(boolean announceStreets);

  private static native void nativeSetSpeedCamManagerMode(int mode);

  public static native void nativeSetRoutingListener(@NonNull RoutingListener listener);

  public static native void nativeSetRouteProgressListener(@NonNull RoutingProgressListener listener);

  public static native void nativeSetRoutingRecommendationListener(@NonNull RoutingRecommendationListener listener);

  // Called when a map tap moves the followed track entry and starts its rebuild.
  public static native void nativeSetTrackEntryTapListener(@NonNull Runnable listener);

  public static native void nativeShowCountry(String countryId, boolean zoomToDownloadButton);

  public static boolean addRoutePoint(RouteMarkData point, boolean allowOptimization)
  {
    return Framework.nativeAddRoutePoint(point.mTitle, point.mSubtitle, point.mPointType, point.mIsMyPosition,
                                         point.mLat, point.mLon, allowOptimization);
  }

  public static native boolean nativeAddRoutePoint(String title, String subtitle, @NonNull RouteMarkType markType,
                                                   boolean isMyPosition, double lat, double lon,
                                                   boolean allowOptimization);

  public static native void nativeReplaceRoutePoint(String title, String subtitle, @NonNull RouteMarkType markType,
                                                    int intermediateIndex, boolean isMyPosition, double lat,
                                                    double lon);

  /**
   * Appends the point to the end of the route: the current finish becomes the last intermediate point and
   * the given point becomes the new finish.
   *
   * @return {@code false} if the route has no finish point or the route points limit is reached.
   */
  public static native boolean nativeContinueRouteToPoint(String title, String subtitle, boolean isMyPosition,
                                                          double lat, double lon);

  public static native void nativeRemoveRoutePoints();

  public static native void nativeRemoveRoutePoint(@NonNull RouteMarkType markType, int intermediateIndex);

  public static native void nativeRemoveIntermediateRoutePoints();

  public static native boolean nativeOptimizeRoutePoints();

  public static native boolean nativeCouldAddIntermediatePoint();

  /** Checks the mark limit even when a route build has failed and routing is inactive. */
  public static native boolean nativeIsRoutePointsLimitReached();

  @NonNull
  public static native RouteMarkData[] nativeGetRoutePoints();

  public static native void nativeMoveRoutePoint(int currentIndex, int targetIndex);

  /**
   * Reverses the complete route, including intermediate points.
   *
   * @return {@code false} without changing points if either endpoint is missing.
   */
  public static native boolean nativeReverseRoutePoints();

  @NonNull
  public static native TransitRouteInfo nativeGetTransitRouteInfo();
  /**
   * Registers all maps(.mwms). Adds them to the models, generates indexes and does all necessary stuff.
   */
  public static native void nativeReloadWorldMaps();

  /**
   * Determines if currently is day or night at the given location. Used to switch day/night styles.
   * @param utcTimeSeconds Unix time in seconds.
   * @param lat latitude of the current location.
   * @param lon longitude of the current location.
   * @return {@code true} if it is day now or {@code false} otherwise.
   */
  public static native boolean nativeIsDayTime(long utcTimeSeconds, double lat, double lon);

  /**
   * Returns the current astronomical day state at the given location.
   */
  public static native @DayTimeType int nativeGetDayTimeType(long utcTimeSeconds, double lat, double lon);

  /**
   * Returns the UTC time in seconds of sunrise for the local day represented by {@code utcTimeSeconds}.
   * Returns -1 for polar day/night.
   */
  public static native long nativeGetSunriseTime(long utcTimeSeconds, double lat, double lon);

  /**
   * Returns the UTC time in seconds of sunset for the local day represented by {@code utcTimeSeconds}.
   * Returns -1 for polar day/night.
   */
  public static native long nativeGetSunsetTime(long utcTimeSeconds, double lat, double lon);

  public static native void nativeGet3dMode(Params3dMode result);
  public static native void nativeSet3dMode(boolean allow3d, boolean allow3dBuildings);

  public static native boolean nativeGetAutoZoomEnabled();
  public static native void nativeSetAutoZoomEnabled(boolean enabled);

  public static native void nativeSetTransitSchemeEnabled(boolean enabled);
  public static native void nativeSaveSettingSchemeEnabled(boolean enabled);
  public static native boolean nativeIsTransitSchemeEnabled();

  public static native void nativeSetIsolinesLayerEnabled(boolean enabled);
  public static native boolean nativeIsIsolinesLayerEnabled();

  public static native void nativeSetOutdoorsLayerEnabled(boolean enabled);
  public static native boolean nativeIsOutdoorsLayerEnabled();

  public static native void nativeSetHikingLayerEnabled(boolean enabled);
  public static native boolean nativeIsHikingLayerEnabled();

  public static native void nativeSetCyclingLayerEnabled(boolean enabled);
  public static native boolean nativeIsCyclingLayerEnabled();

  public static native boolean nativeNeedUpdateForRoutes();

  @NonNull
  public static native MapObject nativeDeleteBookmarkFromMapObject();

  @NonNull
  public static native String nativeGetPoiContactUrl(int metadataType);

  public static native void nativeZoomToPoint(double lat, double lon, int zoom, boolean animate);

  public static native boolean nativeIsDownloadedMapAtScreenCenter();

  public static native String nativeGetActiveObjectFormattedCuisine();

  @Nullable
  public static native RouteInfo[] nativeGetActiveObjectRoutes();

  public static native void nativeShowRouteTransit(int relId);

  public static native void nativeSelectTrackCandidate(int candidateIndex);

  @Nullable
  public static native String nativeGetActiveTransitRouteRef();

  public static native void nativeSetVisibleRect(int left, int top, int right, int bottom);

  // Navigation.
  public static native boolean nativeIsRouteFinished();

  public static native void nativeRunFirstLaunchAnimation();

  public static native boolean nativeHasSavedRoutePoints();
  @UiThread
  public static native boolean nativeLoadRoutePoints();
  @UiThread
  public static native void nativeSaveRoutePoints();
  @UiThread
  public static native void nativeDeleteSavedRoutePoints();
  public static native void nativeMakeCrash();

  public static native void nativeSetPowerManagerFacility(int facilityType, boolean state);
  public static native int nativeGetPowerManagerScheme();
  public static native void nativeSetPowerManagerScheme(int schemeType);

  public static native int nativeGetBookmarksTextPlacement();
  public static native void nativeSetBookmarksTextPlacement(int enumIndex);

  public static native boolean nativeIsShowDownloadedRegions();
  public static native void nativeSetShowDownloadedRegions(boolean show);

  public static native void nativeSetViewportCenter(double lat, double lon, int zoom);
  public static native void nativeStopLocationFollow();

  public static native void nativeSetSearchViewport(double lat, double lon, int zoom);

  /**
   * In case of the app was dumped by system to the hard drive, Java map object can be
   * restored from parcelable, but c++ framework is created from scratch and internal
   * place page object is not initialized. So, do not restore place page in this case.
   *
   * @return true if c++ framework has initialized internal place page object, otherwise - false.
   */
  public static native boolean nativeHasPlacePageInfo();

  public static native void nativeMemoryWarning();

  public static native boolean nativeShouldShowProducts();

  @Nullable
  public static native ProductsConfig nativeGetProductsConfiguration();

  public static native void nativeDidCloseProductsPopup(String reason);

  public static native void nativeDidSelectProduct(String title, String link);

  public static native boolean nativeSaveRoute();

  public static native boolean nativeCanShowCrowdfundingPromo();

  public static native void nativeDidShowDonationPage();

  public static native void nativeResetDonations();
}
