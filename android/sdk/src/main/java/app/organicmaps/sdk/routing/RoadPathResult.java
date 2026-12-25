package app.organicmaps.sdk.routing;

import androidx.annotation.NonNull;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

import app.organicmaps.sdk.location.LatLon;

/**
 * Result of an offline road path calculation along an ordered sequence of stops.
 * Contains the total road distance in meters and one road polyline per consecutive leg
 * ({@code stops[i] -> stops[i + 1]}).
 */
public final class RoadPathResult
{
  public final double totalDistanceMeters;

  @NonNull
  public final List<List<LatLon>> legPolylines;

  /**
   * {@code true} if every consecutive leg was routed successfully on the offline road network.
   * {@code false} if any leg failed to route (e.g. missing map coverage or unrouteable stops).
   */
  public final boolean isComplete;

  public RoadPathResult(double totalDistanceMeters, @NonNull List<List<LatLon>> legPolylines, boolean isComplete)
  {
    this.totalDistanceMeters = totalDistanceMeters;
    final List<List<LatLon>> copiedLegs = new ArrayList<>(legPolylines.size());
    for (List<LatLon> leg : legPolylines)
      copiedLegs.add(Collections.unmodifiableList(new ArrayList<>(leg)));
    this.legPolylines = Collections.unmodifiableList(copiedLegs);
    this.isComplete = isComplete;
  }
}
