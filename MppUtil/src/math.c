#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"

static double
approx(double t, int flag)
{
  static const double gaucon[] = {
    .10984661773239E-6,
    .274100549062517E-4,
    .120012384541901E-1,
    .255758400033573,
    1.0,
    .6207981783784,
    .505300845045718E-1,
    .221326694412374E-2,
    .722351199288358E-1,
    .472899800222222,
    .713433125153414,
    .252771250307626,
    .129635913467631E-1
  };
  double x, xn, xd;
  int i;

  xn = gaucon[1] - gaucon[0]*t;
  for (i = 2; i < 7; i++)
    xn = xn * t + gaucon[i];
  xd = gaucon[7];
  for (i = 8; i < 13; i++)
    xd = t * xd + gaucon[i];
  x = t - xn/xd;
  return (flag ? -x : x);
}

double
rtlnorminv (double prob)
{
  int flag = prob > 0.5;
  if (prob <= 4.1826E-284)
    return 36.0;
  if (flag) {
    prob = 1.0 - prob;
    if (prob == 0.0)
      return -8.22208;
  }
  return approx(sqrt(-2.0 * log(prob)), flag);
}
