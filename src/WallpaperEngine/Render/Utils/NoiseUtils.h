#pragma once

#include <cmath>
#include <glm/glm.hpp>

namespace WallpaperEngine::Render::Utils {

// Perlin noise permutation table
static const unsigned char PERLIN_PERM[]
    = { 151, 160, 137, 91, 90, 15, 131, 13, 201, 95, 96, 53, 194, 233, 7, 225, 140, 36, 103, 30, 69, 142, 8, 99, 37,
	240, 21, 10, 23, 190, 6, 148, 247, 120, 234, 75, 0, 26, 197, 62, 94, 252, 219, 203, 117, 35, 11, 32, 57, 177,
	33, 88, 237, 149, 56, 87, 174, 20, 125, 136, 171, 168, 68, 175, 74, 165, 71, 134, 139, 48, 27, 166, 77, 146,
	158, 231, 83, 111, 229, 122, 60, 211, 133, 230, 220, 105, 92, 41, 55, 46, 245, 40, 244, 102, 143, 54, 65, 25,
	63, 161, 1, 216, 80, 73, 209, 76, 132, 187, 208, 89, 18, 169, 200, 196, 135, 130, 116, 188, 159, 86, 164, 100,
	109, 198, 173, 186, 3, 64, 52, 217, 226, 250, 124, 123, 5, 202, 38, 147, 118, 126, 255, 82, 85, 212, 207, 206,
	59, 227, 47, 16, 58, 17, 182, 189, 28, 42, 223, 183, 170, 213, 119, 248, 152, 2, 44, 154, 163, 70, 221, 153,
	101, 155, 167, 43, 172, 9, 129, 22, 39, 253, 19, 98, 108, 110, 79, 113, 224, 232, 178, 185, 112, 104, 218, 246,
	97, 228, 251, 34, 242, 193, 238, 210, 144, 12, 191, 179, 162, 241, 81, 51, 145, 235, 249, 14, 239, 107, 49, 192,
	214, 31, 181, 199, 106, 157, 184, 84, 204, 176, 115, 121, 50, 45, 127, 4, 150, 254, 138, 236, 205, 93, 222, 114,
	67, 29, 24, 72, 243, 141, 128, 195, 78, 66, 215, 61, 156, 180,
	// Duplicate for wrapping
	151, 160, 137, 91, 90, 15, 131, 13, 201, 95, 96, 53, 194, 233, 7, 225, 140, 36, 103, 30, 69, 142, 8, 99, 37,
	240, 21, 10, 23, 190, 6, 148, 247, 120, 234, 75, 0, 26, 197, 62, 94, 252, 219, 203, 117, 35, 11, 32, 57, 177,
	33, 88, 237, 149, 56, 87, 174, 20, 125, 136, 171, 168, 68, 175, 74, 165, 71, 134, 139, 48, 27, 166, 77, 146,
	158, 231, 83, 111, 229, 122, 60, 211, 133, 230, 220, 105, 92, 41, 55, 46, 245, 40, 244, 102, 143, 54, 65, 25,
	63, 161, 1, 216, 80, 73, 209, 76, 132, 187, 208, 89, 18, 169, 200, 196, 135, 130, 116, 188, 159, 86, 164, 100,
	109, 198, 173, 186, 3, 64, 52, 217, 226, 250, 124, 123, 5, 202, 38, 147, 118, 126, 255, 82, 85, 212, 207, 206,
	59, 227, 47, 16, 58, 17, 182, 189, 28, 42, 223, 183, 170, 213, 119, 248, 152, 2, 44, 154, 163, 70, 221, 153,
	101, 155, 167, 43, 172, 9, 129, 22, 39, 253, 19, 98, 108, 110, 79, 113, 224, 232, 178, 185, 112, 104, 218, 246,
	97, 228, 251, 34, 242, 193, 238, 210, 144, 12, 191, 179, 162, 241, 81, 51, 145, 235, 249, 14, 239, 107, 49, 192,
	214, 31, 181, 199, 106, 157, 184, 84, 204, 176, 115, 121, 50, 45, 127, 4, 150, 254, 138, 236, 205, 93, 222, 114,
	67, 29, 24, 72, 243, 141, 128, 195, 78, 66, 215, 61, 156, 180 };

// Perlin noise gradient function
inline double perlinGrad (int hash, double x, double y, double z) {
    switch (hash & 0xF) {
	case 0x0:
	    return x + y;
	case 0x1:
	    return -x + y;
	case 0x2:
	    return x - y;
	case 0x3:
	    return -x - y;
	case 0x4:
	    return x + z;
	case 0x5:
	    return -x + z;
	case 0x6:
	    return x - z;
	case 0x7:
	    return -x - z;
	case 0x8:
	    return y + z;
	case 0x9:
	    return -y + z;
	case 0xA:
	    return y - z;
	case 0xB:
	    return -y - z;
	case 0xC:
	    return y + x;
	case 0xD:
	    return -y + z;
	case 0xE:
	    return y - x;
	case 0xF:
	    return -y - z;
	default:
	    return 0;
    }
}

// Perlin noise ease curve (6t^5 - 15t^4 + 10t^3)
inline double perlinEase (double t) { return t * t * t * (t * (t * 6.0 - 15.0) + 10.0); }

// Linear interpolation
inline double lerpDouble (double t, double a, double b) { return a + t * (b - a); }

// Perlin noise implementation
inline double perlinNoise (double x, double y, double z) {
    int X = static_cast<int> (std::floor (x)) & 255;
    int Y = static_cast<int> (std::floor (y)) & 255;
    int Z = static_cast<int> (std::floor (z)) & 255;

    x -= std::floor (x);
    y -= std::floor (y);
    z -= std::floor (z);

    double u = perlinEase (x);
    double v = perlinEase (y);
    double w = perlinEase (z);

    int A = PERLIN_PERM[X] + Y;
    int AA = PERLIN_PERM[A] + Z;
    int AB = PERLIN_PERM[A + 1] + Z;
    int B = PERLIN_PERM[X + 1] + Y;
    int BA = PERLIN_PERM[B] + Z;
    int BB = PERLIN_PERM[B + 1] + Z;

    return lerpDouble (
	w,
	lerpDouble (
	    v, lerpDouble (u, perlinGrad (PERLIN_PERM[AA], x, y, z), perlinGrad (PERLIN_PERM[BA], x - 1, y, z)),
	    lerpDouble (u, perlinGrad (PERLIN_PERM[AB], x, y - 1, z), perlinGrad (PERLIN_PERM[BB], x - 1, y - 1, z))
	),
	lerpDouble (
	    v,
	    lerpDouble (
		u, perlinGrad (PERLIN_PERM[AA + 1], x, y, z - 1), perlinGrad (PERLIN_PERM[BA + 1], x - 1, y, z - 1)
	    ),
	    lerpDouble (
		u, perlinGrad (PERLIN_PERM[AB + 1], x, y - 1, z - 1),
		perlinGrad (PERLIN_PERM[BB + 1], x - 1, y - 1, z - 1)
	    )
	)
    );
}

// Gradient vector behind perlinGrad: perlinGrad (hash, x, y, z) == dot (perlinGradVector (hash), {x, y, z})
inline glm::dvec3 perlinGradVector (const int hash) {
    static const glm::dvec3 vectors[16] = {
	{ 1, 1, 0 }, { -1, 1, 0 }, { 1, -1, 0 }, { -1, -1, 0 }, { 1, 0, 1 }, { -1, 0, 1 }, { 1, 0, -1 }, { -1, 0, -1 },
	{ 0, 1, 1 }, { 0, -1, 1 }, { 0, 1, -1 }, { 0, -1, -1 }, { 1, 1, 0 }, { 0, -1, 1 }, { -1, 1, 0 }, { 0, -1, -1 },
    };
    return vectors[hash & 0xF];
}

// Analytic gradient of perlinNoise: one pass instead of six finite-difference samples
inline glm::dvec3 perlinNoiseGradient (double x, double y, double z) {
    const int X = static_cast<int> (std::floor (x)) & 255;
    const int Y = static_cast<int> (std::floor (y)) & 255;
    const int Z = static_cast<int> (std::floor (z)) & 255;

    x -= std::floor (x);
    y -= std::floor (y);
    z -= std::floor (z);

    const double u = perlinEase (x), v = perlinEase (y), w = perlinEase (z);
    // derivative of the ease curve: 30t^4 - 60t^3 + 30t^2
    const double du = 30.0 * x * x * (x - 1.0) * (x - 1.0);
    const double dv = 30.0 * y * y * (y - 1.0) * (y - 1.0);
    const double dw = 30.0 * z * z * (z - 1.0) * (z - 1.0);

    const int A = PERLIN_PERM[X] + Y, AA = PERLIN_PERM[A] + Z, AB = PERLIN_PERM[A + 1] + Z;
    const int B = PERLIN_PERM[X + 1] + Y, BA = PERLIN_PERM[B] + Z, BB = PERLIN_PERM[B + 1] + Z;

    // corner gradients and their dot products, corners a..h = 000, 100, 010, 110, 001, 101, 011, 111
    const glm::dvec3 ga = perlinGradVector (PERLIN_PERM[AA]), gb = perlinGradVector (PERLIN_PERM[BA]);
    const glm::dvec3 gc = perlinGradVector (PERLIN_PERM[AB]), gd = perlinGradVector (PERLIN_PERM[BB]);
    const glm::dvec3 ge = perlinGradVector (PERLIN_PERM[AA + 1]), gf = perlinGradVector (PERLIN_PERM[BA + 1]);
    const glm::dvec3 gg = perlinGradVector (PERLIN_PERM[AB + 1]), gh = perlinGradVector (PERLIN_PERM[BB + 1]);

    const double va = glm::dot (ga, { x, y, z }), vb = glm::dot (gb, { x - 1, y, z });
    const double vc = glm::dot (gc, { x, y - 1, z }), vd = glm::dot (gd, { x - 1, y - 1, z });
    const double ve = glm::dot (ge, { x, y, z - 1 }), vf = glm::dot (gf, { x - 1, y, z - 1 });
    const double vg = glm::dot (gg, { x, y - 1, z - 1 }), vh = glm::dot (gh, { x - 1, y - 1, z - 1 });

    // perlinNoise written as k0 + k1 u + k2 v + k3 w + k4 uv + k5 vw + k6 wu + k7 uvw
    const double k1 = vb - va, k2 = vc - va, k3 = ve - va;
    const double k4 = va - vb - vc + vd, k5 = va - vc - ve + vg, k6 = va - vb - ve + vf;
    const double k7 = -va + vb + vc - vd + ve - vf - vg + vh;

    return ga + u * (gb - ga) + v * (gc - ga) + w * (ge - ga) + u * v * (ga - gb - gc + gd)
	+ v * w * (ga - gc - ge + gg) + w * u * (ga - gb - ge + gf)
	+ u * v * w * (-ga + gb + gc - gd + ge - gf - gg + gh)
	+ glm::dvec3 (
	       du * (k1 + k4 * v + k6 * w + k7 * v * w), dv * (k2 + k5 * w + k4 * u + k7 * w * u),
	       dw * (k3 + k6 * u + k5 * v + k7 * u * v)
	);
}

// Curl noise - smooth, swirling patterns ideal for fluid-like particle motion: the curl of three noise fields
// (perlinNoise at fixed offsets), from their analytic gradients
inline glm::vec3 curlNoise (const glm::vec3& p) {
    const glm::dvec3 nx = perlinNoiseGradient (p.x, p.y, p.z);
    const glm::dvec3 ny = perlinNoiseGradient (p.x + 89.2, p.y + 33.1, p.z + 57.3);
    const glm::dvec3 nz = perlinNoiseGradient (p.x + 100.3, p.y + 120.1, p.z + 142.2);

    return glm::vec3 (nz.y - ny.z, nx.z - nz.x, ny.x - nx.y);
}

} // namespace WallpaperEngine::Render::Utils
