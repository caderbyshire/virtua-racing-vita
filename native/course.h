#ifndef VR_COURSE_H
#define VR_COURSE_H
#include <stdbool.h>
#include <stdint.h>

enum { VR_COURSES = 3 };
typedef enum { VR_BIG_FOREST, VR_BAY_BRIDGE, VR_ACROPOLIS } VRCourse;
typedef struct { float x, y, z; } VRPoint;
typedef struct {
    VRPoint corners[4], centre;
    uint32_t info;
} VRRoadQuad;

typedef struct VRCourseData VRCourseData;
VRCourseData *vr_course_load(const char *path);
void vr_course_free(VRCourseData *data);
const char *vr_course_name(VRCourse course);
int vr_course_count(VRCourse course);
int vr_course_rom_id(VRCourse course);
const unsigned char *vr_course_candidates(const VRCourseData *data, VRCourse course, unsigned offset, unsigned *count);
bool vr_course_quad(const VRCourseData *data, VRCourse course, unsigned index, VRRoadQuad *quad);
#endif
