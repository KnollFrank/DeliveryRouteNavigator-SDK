package app.organicmaps.sdk;

import org.junit.Assert;
import org.junit.Test;

import java.util.ArrayList;
import java.util.List;

import app.organicmaps.sdk.location.LatLon;

public class MapPolylineTest
{
  @Test
  public void testMapPolylineDefaultsAndDefensiveCopy()
  {
    final List<LatLon> points = new ArrayList<>();
    points.add(new LatLon(48.1, 11.5));
    points.add(new LatLon(48.2, 11.6));

    final MapPolyline polyline = new MapPolyline(points, MapPolyline.DEFAULT_COLOR, MapPolyline.DEFAULT_WIDTH_DP);
    points.clear();

    Assert.assertEquals(2, polyline.getPoints().size());
    Assert.assertEquals(MapPolyline.DEFAULT_COLOR, polyline.getColorArgb());
    Assert.assertEquals(MapPolyline.DEFAULT_WIDTH_DP, polyline.getWidthDp(), 1e-6f);
    Assert.assertEquals(MapPolyline.NO_OUTLINE_COLOR, polyline.getOutlineColorArgb());
    Assert.assertEquals(0.0f, polyline.getOutlineWidthDp(), 1e-6f);
  }

  @Test
  public void testMapPolylineWithOutline()
  {
    final List<LatLon> points = List.of(new LatLon(48.1, 11.5), new LatLon(48.2, 11.6));
    final MapPolyline polyline = new MapPolyline(points, 0xFF1E88E5, 5.0f, 0xFFFFFFFF, 1.5f);

    Assert.assertEquals(0xFF1E88E5, polyline.getColorArgb());
    Assert.assertEquals(5.0f, polyline.getWidthDp(), 1e-6f);
    Assert.assertEquals(0xFFFFFFFF, polyline.getOutlineColorArgb());
    Assert.assertEquals(1.5f, polyline.getOutlineWidthDp(), 1e-6f);
  }
}
