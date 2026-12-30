package app.organicmaps.sdk.routing;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

import java.util.ArrayList;
import java.util.List;

import app.organicmaps.sdk.location.LatLon;

public class RoadLegsResultTest
{
  @Test
  public void testDefensiveCopyAndFields()
  {
    final double[] distances = new double[] {100.5, 250.0};
    final double[] durations = new double[] {12.0, 30.5};
    final List<LatLon> leg0 = new ArrayList<>();
    leg0.add(new LatLon(48.1, 9.1));
    leg0.add(new LatLon(48.2, 9.2));
    final List<List<LatLon>> legs = new ArrayList<>();
    legs.add(leg0);

    final RoadLegsResult result = new RoadLegsResult(distances, durations, legs, true);
    distances[0] = -1.0;
    durations[0] = -1.0;
    leg0.clear();
    legs.clear();

    assertTrue(result.isComplete);
    assertEquals(2, result.size());
    assertEquals(100.5, result.distancesMeters[0], 1e-6);
    assertEquals(30.5, result.durationsSeconds[1], 1e-6);
    assertEquals(1, result.legPolylines.size());
    assertEquals(2, result.legPolylines.get(0).size());
  }

  @Test
  public void testPartialResultWithoutPolylines()
  {
    final RoadLegsResult result =
        new RoadLegsResult(new double[] {42.0}, new double[] {5.0}, List.of(), false);
    assertFalse(result.isComplete);
    assertEquals(1, result.size());
    assertTrue(result.legPolylines.isEmpty());
  }
}
