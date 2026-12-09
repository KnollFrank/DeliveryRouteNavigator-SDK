package app.organicmaps.sdk.location;

import org.junit.Assert;
import org.junit.Test;

public class LatLonTest {

    @Test
    public void testConstructorAndGetters() {
        final LatLon latLon = new LatLon(52.5200, 13.4050);
        Assert.assertEquals(52.5200, latLon.lat(), 1e-6);
        Assert.assertEquals(13.4050, latLon.lon(), 1e-6);
        Assert.assertEquals(52.5200, latLon.getLat(), 1e-6);
        Assert.assertEquals(13.4050, latLon.getLon(), 1e-6);
        Assert.assertTrue(latLon.isValid());
    }

    @Test
    public void testZeroAndInvalid() {
        final LatLon zero = LatLon.zero();
        Assert.assertEquals(0.0, zero.lat(), 1e-6);
        Assert.assertEquals(0.0, zero.lon(), 1e-6);
        Assert.assertTrue(zero.isValid());

        final LatLon invalid = LatLon.invalid();
        Assert.assertEquals(LatLon.INVALID, invalid.lat(), 1e-6);
        Assert.assertEquals(LatLon.INVALID, invalid.lon(), 1e-6);
        Assert.assertFalse(invalid.isValid());
    }

    @Test
    public void testEqualsAndHashCode() {
        final LatLon p1 = new LatLon(48.1351, 11.5820);
        final LatLon p2 = new LatLon(48.1351, 11.5820);
        final LatLon p3 = new LatLon(53.5511, 9.9937);

        Assert.assertEquals(p1, p2);
        Assert.assertEquals(p1.hashCode(), p2.hashCode());
        Assert.assertNotEquals(p1, p3);
        Assert.assertNotNull(p1.toString());
    }
}
