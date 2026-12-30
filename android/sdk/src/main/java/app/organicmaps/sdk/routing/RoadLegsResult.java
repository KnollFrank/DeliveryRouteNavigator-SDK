package app.organicmaps.sdk.routing;

import androidx.annotation.NonNull;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;

import app.organicmaps.sdk.location.LatLon;

/**
 * Result of a batch offline road leg calculation for directed coordinate pairs ({@code from[i] -> to[i]}).
 * Contains per-leg road distances (meters), estimated durations (seconds), and optional polylines.
 * When {@link #isComplete} is {@code false}, the arrays and {@link #legPolylines} may contain the
 * prefix of legs calculated before failure or cancellation.
 */
public final class RoadLegsResult
{
  @NonNull
  public final double[] distancesMeters;

  @NonNull
  public final double[] durationsSeconds;

  /**
   * Per-leg WGS84 polylines when requested ({@code includePolylines = true}), or an empty list otherwise.
   */
  @NonNull
  public final List<List<LatLon>> legPolylines;

  /**
   * {@code true} if every requested directed pair routed successfully on the offline road network.
   */
  public final boolean isComplete;

  public RoadLegsResult(
      @NonNull double[] distancesMeters,
      @NonNull double[] durationsSeconds,
      @NonNull List<List<LatLon>> legPolylines,
      boolean isComplete)
  {
    this.distancesMeters = Arrays.copyOf(distancesMeters, distancesMeters.length);
    this.durationsSeconds = Arrays.copyOf(durationsSeconds, durationsSeconds.length);
    final List<List<LatLon>> copiedLegs = new ArrayList<>(legPolylines.size());
    for (List<LatLon> leg : legPolylines)
      copiedLegs.add(Collections.unmodifiableList(new ArrayList<>(leg)));
    this.legPolylines = Collections.unmodifiableList(copiedLegs);
    this.isComplete = isComplete;
  }

  public int size()
  {
    return distancesMeters.length;
  }
}
