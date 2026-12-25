package app.organicmaps.sdk;

import androidx.annotation.ColorInt;
import androidx.annotation.NonNull;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

import app.organicmaps.sdk.location.LatLon;

/**
 * Immutable descriptor for a non-persistent custom polyline displayed on the map independently of
 * active routing or saved bookmarks.
 */
public final class MapPolyline
{
  /** Default stroke color for custom polylines. */
  @ColorInt
  public static final int DEFAULT_COLOR = 0xFF1E88E5;

  /** Transparent outline color (disables outline rendering). */
  @ColorInt
  public static final int NO_OUTLINE_COLOR = 0x00000000;

  /** Default stroke width in density-independent pixels. */
  public static final float DEFAULT_WIDTH_DP = 5.0f;

  @NonNull
  private final List<LatLon> mPoints;
  @ColorInt
  private final int mColorArgb;
  private final float mWidthDp;
  @ColorInt
  private final int mOutlineColorArgb;
  private final float mOutlineWidthDp;

  /**
   * Creates a custom map polyline without an outline.
   *
   * @param points    Ordered polyline vertices in WGS84 degrees.
   * @param colorArgb Stroke color in ARGB format (alpha channel supported).
   * @param widthDp   Stroke width in density-independent pixels.
   */
  public MapPolyline(@NonNull List<LatLon> points, @ColorInt int colorArgb, float widthDp)
  {
    this(points, colorArgb, widthDp, NO_OUTLINE_COLOR, 0.0f);
  }

  /**
   * Creates a custom map polyline with optional outline styling.
   *
   * @param points           Ordered polyline vertices in WGS84 degrees.
   * @param colorArgb        Inner stroke color in ARGB format (alpha channel supported).
   * @param widthDp          Inner stroke width in density-independent pixels.
   * @param outlineColorArgb Outline color in ARGB format (ignored when alpha is 0 or {@code outlineWidthDp <= 0}).
   * @param outlineWidthDp   Outline thickness on each side of the stroke in density-independent pixels.
   */
  public MapPolyline(@NonNull List<LatLon> points, @ColorInt int colorArgb, float widthDp,
                     @ColorInt int outlineColorArgb, float outlineWidthDp)
  {
    mPoints = Collections.unmodifiableList(new ArrayList<>(points));
    mColorArgb = colorArgb;
    mWidthDp = widthDp;
    mOutlineColorArgb = outlineColorArgb;
    mOutlineWidthDp = outlineWidthDp;
  }

  /** @return Unmodifiable list of polyline vertices in WGS84 degrees. */
  @NonNull
  public List<LatLon> getPoints()
  {
    return mPoints;
  }

  /** @return Inner stroke color in ARGB format. */
  @ColorInt
  public int getColorArgb()
  {
    return mColorArgb;
  }

  /** @return Inner stroke width in density-independent pixels. */
  public float getWidthDp()
  {
    return mWidthDp;
  }

  /** @return Outline color in ARGB format. */
  @ColorInt
  public int getOutlineColorArgb()
  {
    return mOutlineColorArgb;
  }

  /** @return Outline thickness on each side of the stroke in density-independent pixels. */
  public float getOutlineWidthDp()
  {
    return mOutlineWidthDp;
  }
}
