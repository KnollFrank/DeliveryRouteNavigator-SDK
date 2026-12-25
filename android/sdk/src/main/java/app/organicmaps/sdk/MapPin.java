package app.organicmaps.sdk;

import androidx.annotation.ColorInt;
import androidx.annotation.IntDef;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;

import java.lang.annotation.Retention;
import java.lang.annotation.RetentionPolicy;

/**
 * Immutable descriptor for a non-persistent custom map pin displayed on the map independently of
 * active routing or saved bookmarks.
 */
public final class MapPin
{
  /** Renders a colored circular badge with optional centered badge text. */
  public static final int STYLE_CIRCLE = 0;

  /** Renders the built-in route start marker icon. */
  public static final int STYLE_START = 1;

  /** Renders the built-in route finish marker icon. */
  public static final int STYLE_FINISH = 2;

  /** Default fill color for {@link #STYLE_CIRCLE} pins. */
  @ColorInt
  public static final int DEFAULT_FILL_COLOR = 0xFF1E88E5;

  /** Default outline color for {@link #STYLE_CIRCLE} pins. */
  @ColorInt
  public static final int DEFAULT_OUTLINE_COLOR = 0xFFFFFFFF;

  /** Default badge text color for {@link #STYLE_CIRCLE} pins. */
  @ColorInt
  public static final int DEFAULT_BADGE_TEXT_COLOR = 0xFFFFFFFF;

  /** Visual style of a {@link MapPin}. */
  @Retention(RetentionPolicy.SOURCE)
  @IntDef({STYLE_CIRCLE, STYLE_START, STYLE_FINISH})
  public @interface Style
  {}

  private final double mLat;
  private final double mLon;
  @NonNull
  private final String mTitle;
  @NonNull
  private final String mSubtitle;
  @NonNull
  private final String mBadgeText;
  @Style
  private final int mStyle;
  @ColorInt
  private final int mFillColorArgb;
  @ColorInt
  private final int mOutlineColorArgb;
  @ColorInt
  private final int mBadgeTextColorArgb;

  /**
   * Creates a custom map pin with full styling control.
   *
   * @param lat                Latitude in WGS84 degrees.
   * @param lon                Longitude in WGS84 degrees.
   * @param title              Optional primary label rendered below the pin.
   * @param subtitle           Optional secondary label rendered below the title.
   * @param badgeText          Optional short text centered inside a {@link #STYLE_CIRCLE} pin.
   * @param style              Visual style ({@link #STYLE_CIRCLE}, {@link #STYLE_START}, or {@link #STYLE_FINISH}).
   * @param fillColorArgb      Fill color in ARGB format (used by {@link #STYLE_CIRCLE}).
   * @param outlineColorArgb   Outline color in ARGB format (used by {@link #STYLE_CIRCLE}).
   * @param badgeTextColorArgb Badge text color in ARGB format (used by {@link #STYLE_CIRCLE}).
   */
  public MapPin(double lat, double lon, @Nullable String title, @Nullable String subtitle,
                @Nullable String badgeText, @Style int style, @ColorInt int fillColorArgb,
                @ColorInt int outlineColorArgb, @ColorInt int badgeTextColorArgb)
  {
    mLat = lat;
    mLon = lon;
    mTitle = title != null ? title : "";
    mSubtitle = subtitle != null ? subtitle : "";
    mBadgeText = badgeText != null ? badgeText : "";
    mStyle = style;
    mFillColorArgb = fillColorArgb;
    mOutlineColorArgb = outlineColorArgb;
    mBadgeTextColorArgb = badgeTextColorArgb;
  }

  /**
   * Creates a pin rendered with the start icon.
   *
   * @param lat      Latitude in WGS84 degrees.
   * @param lon      Longitude in WGS84 degrees.
   * @param title    Optional primary label.
   * @param subtitle Optional secondary label.
   * @return A {@link MapPin} using {@link #STYLE_START}.
   */
  @NonNull
  public static MapPin start(double lat, double lon, @Nullable String title, @Nullable String subtitle)
  {
    return new MapPin(lat, lon, title, subtitle, "", STYLE_START,
                      DEFAULT_FILL_COLOR, DEFAULT_OUTLINE_COLOR, DEFAULT_BADGE_TEXT_COLOR);
  }

  /**
   * Creates a pin rendered with the finish icon.
   *
   * @param lat      Latitude in WGS84 degrees.
   * @param lon      Longitude in WGS84 degrees.
   * @param title    Optional primary label.
   * @param subtitle Optional secondary label.
   * @return A {@link MapPin} using {@link #STYLE_FINISH}.
   */
  @NonNull
  public static MapPin finish(double lat, double lon, @Nullable String title, @Nullable String subtitle)
  {
    return new MapPin(lat, lon, title, subtitle, "", STYLE_FINISH,
                      DEFAULT_FILL_COLOR, DEFAULT_OUTLINE_COLOR, DEFAULT_BADGE_TEXT_COLOR);
  }

  /**
   * Creates a circular badge pin with customizable colors and centered text.
   *
   * @param lat                Latitude in WGS84 degrees.
   * @param lon                Longitude in WGS84 degrees.
   * @param badgeText          Short text centered inside the circle (e.g. {@code "A"} or {@code "1"}).
   * @param title              Optional primary label.
   * @param subtitle           Optional secondary label.
   * @param fillColorArgb      Circle fill color in ARGB format.
   * @param outlineColorArgb   Circle outline color in ARGB format.
   * @param badgeTextColorArgb Badge text color in ARGB format.
   * @return A {@link MapPin} using {@link #STYLE_CIRCLE}.
   */
  @NonNull
  public static MapPin circle(double lat, double lon, @Nullable String badgeText,
                              @Nullable String title, @Nullable String subtitle,
                              @ColorInt int fillColorArgb, @ColorInt int outlineColorArgb,
                              @ColorInt int badgeTextColorArgb)
  {
    return new MapPin(lat, lon, title, subtitle, badgeText, STYLE_CIRCLE,
                      fillColorArgb, outlineColorArgb, badgeTextColorArgb);
  }

  /** @return Latitude in WGS84 degrees. */
  public double getLat()
  {
    return mLat;
  }

  /** @return Longitude in WGS84 degrees. */
  public double getLon()
  {
    return mLon;
  }

  /** @return Primary label (empty string if unset). */
  @NonNull
  public String getTitle()
  {
    return mTitle;
  }

  /** @return Secondary label (empty string if unset). */
  @NonNull
  public String getSubtitle()
  {
    return mSubtitle;
  }

  /** @return Short badge text centered in circular pins (empty string if unset). */
  @NonNull
  public String getBadgeText()
  {
    return mBadgeText;
  }

  /** @return Visual style constant ({@link #STYLE_CIRCLE}, {@link #STYLE_START}, or {@link #STYLE_FINISH}). */
  @Style
  public int getStyle()
  {
    return mStyle;
  }

  /** @return Circle fill color in ARGB format. */
  @ColorInt
  public int getFillColorArgb()
  {
    return mFillColorArgb;
  }

  /** @return Circle outline color in ARGB format. */
  @ColorInt
  public int getOutlineColorArgb()
  {
    return mOutlineColorArgb;
  }

  /** @return Badge text color in ARGB format. */
  @ColorInt
  public int getBadgeTextColorArgb()
  {
    return mBadgeTextColorArgb;
  }
}
