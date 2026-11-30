#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "WallpaperEngine/Render/Utils/NoiseUtils.h"

using Catch::Approx;
using namespace WallpaperEngine::Render::Utils;

namespace {
// derivative of perlinNoise along one axis by central differences, in double
glm::dvec3 finiteGradient (const glm::dvec3& p) {
    const double e = 1e-6;
    return {
	(perlinNoise (p.x + e, p.y, p.z) - perlinNoise (p.x - e, p.y, p.z)) / (2 * e),
	(perlinNoise (p.x, p.y + e, p.z) - perlinNoise (p.x, p.y - e, p.z)) / (2 * e),
	(perlinNoise (p.x, p.y, p.z + e) - perlinNoise (p.x, p.y, p.z - e)) / (2 * e),
    };
}
} // namespace

TEST_CASE ("perlinGradVector matches perlinGrad") {
    for (int hash = 0; hash < 16; hash++) {
	CHECK (
	    glm::dot (perlinGradVector (hash), glm::dvec3 (0.3, -0.7, 1.9))
	    == Approx (perlinGrad (hash, 0.3, -0.7, 1.9))
	);
    }
}

TEST_CASE ("The analytic noise gradient matches finite differences") {
    for (const glm::dvec3 p :
	 { glm::dvec3 (0.25, 0.5, 0.75), glm::dvec3 (12.3, -4.56, 7.89), glm::dvec3 (300.1, 2.2, -45.6) }) {
	const glm::dvec3 analytic = perlinNoiseGradient (p.x, p.y, p.z);
	const glm::dvec3 finite = finiteGradient (p);

	for (int axis = 0; axis < 3; axis++) {
	    CHECK (analytic[axis] == Approx (finite[axis]).margin (1e-5));
	}
    }
}

TEST_CASE ("curlNoise is the curl of the three offset noise fields") {
    const glm::vec3 p (3.7f, -1.2f, 8.4f);
    const glm::dvec3 nx = finiteGradient (p), ny = finiteGradient (glm::dvec3 (p) + glm::dvec3 (89.2, 33.1, 57.3)),
		     nz = finiteGradient (glm::dvec3 (p) + glm::dvec3 (100.3, 120.1, 142.2));
    const glm::vec3 curl = curlNoise (p);

    CHECK (curl.x == Approx (nz.y - ny.z).margin (1e-4));
    CHECK (curl.y == Approx (nx.z - nz.x).margin (1e-4));
    CHECK (curl.z == Approx (ny.x - nx.y).margin (1e-4));
}
