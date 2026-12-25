package app.organicmaps.sdk.routing;

import org.junit.Assert;
import org.junit.Test;

import java.util.ArrayList;
import java.util.List;

import app.organicmaps.sdk.location.LatLon;

public class RoadPathResultTest
{
  @Test
  public void testRoadPathResultDefensiveCopyAndFields()
  {
    final List<LatLon> leg = new ArrayList<>();
    leg.add(new LatLon(48.1, 11.5));
    leg.add(new LatLon(48.2, 11.6));
    final List<List<LatLon>> legs = new ArrayList<>();
    legs.add(leg);

    final RoadPathResult result = new RoadPathResult(1234.5, legs, true);
    leg.clear();
    legs.clear();

    Assert.assertTrue(result.isComplete);
    Assert.assertEquals(1234.5, result.totalDistanceMeters, 1e-6);
    Assert.assertEquals(1, result.legPolylines.size());
    Assert.assertEquals(2, result.legPolylines.get(0).size());
  }
}
