package app.organicmaps.sdk.routing;

import androidx.annotation.Keep;

/**
 * Callback polled natively before calculating each leg in {@link app.organicmaps.sdk.Framework#calculateRoadLegs}.
 */
@Keep
@FunctionalInterface
public interface RoadLegsCancelChecker
{
  /**
   * @return {@code true} to abort calculation of any remaining legs.
   */
  @Keep
  boolean isCanceled();
}
