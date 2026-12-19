/*
 * 3D Lava Lamp screen saver for Haiku.
 * Copyright 2026.
 * Distributed under the terms of the MIT License.
 */

#include <ScreenSaver.h>
#include <OS.h>
#include <GLView.h>
#include <GL/gl.h>
#include <GL/glu.h>
#include <cmath>
#include <algorithm>
#include <vector>

#include <LayoutBuilder.h>
#include <StringView.h>

namespace {

const float kPi = 3.14159265358979323846f;

struct Blob {
	float x, y, z;
	float phase;
	float radius;
	float speed;
};

class LavaLampView : public BGLView {
public:
	LavaLampView(BRect frame)
		: BGLView(frame, "LavaLamp3DView", B_FOLLOW_ALL,
			B_WILL_DRAW | B_FRAME_EVENTS,
			BGL_RGB | BGL_DOUBLE | BGL_DEPTH),
		fTime(0.0f), fGridLevel(1), fFrameCount(0),
		fRenderTimeAccum(0), fWidth(frame.Width() + 1), fHeight(frame.Height() + 1)
	{
		for (int i = 0; i < 9; ++i) {
			Blob blob;
			blob.x = 0.18f * std::sin(i * 2.1f);
			blob.y = -0.82f + i * 0.20f;
			blob.z = 0.12f * std::cos(i * 1.7f);
			blob.phase = i * 0.83f;
			blob.radius = 0.13f + 0.045f * (i % 3);
			blob.speed = 0.22f + 0.035f * (i % 4);
			fBlobs.push_back(blob);
		}
	}

	void AttachedToWindow() override
	{
		BGLView::AttachedToWindow();
		LockGL();
		glClearColor(0.008f, 0.006f, 0.025f, 1.0f);
		glEnable(GL_DEPTH_TEST);
		glDepthFunc(GL_LEQUAL);
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		glEnable(GL_LIGHTING);
		// Correct normals after the non-uniform scaling used by the vessel caps.
		glEnable(GL_NORMALIZE);
		glEnable(GL_LIGHT0);
		glEnable(GL_LIGHT1);
		glEnable(GL_COLOR_MATERIAL);
		glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
		glShadeModel(GL_SMOOTH);
		glHint(GL_PERSPECTIVE_CORRECTION_HINT, GL_NICEST);
		_SetProjection();
		UnlockGL();
	}

	void FrameResized(float width, float height) override
	{
		BGLView::FrameResized(width, height);
		fWidth = width + 1;
		fHeight = height + 1;
		if (Window() != NULL && LockGL()) {
			_SetProjection();
			UnlockGL();
		}
	}

	void Advance()
	{
		fTime += 0.016f;
		for (size_t i = 0; i < fBlobs.size(); ++i) {
			Blob& b = fBlobs[i];
			// Oscillate continuously instead of wrapping abruptly at the ends.
			float cycle = fTime * b.speed * 0.72f + b.phase;
			b.y = -0.04f + 0.72f * std::sin(cycle);
			b.x = 0.16f * std::sin(fTime * 0.72f + b.phase
				+ 0.22f * std::sin(cycle * 0.7f));
			b.z = 0.12f * std::cos(fTime * 0.55f + b.phase * 1.4f);
		}
		if (!LockGL())
			return;
		bigtime_t start = system_time();
		_Render();
		bigtime_t elapsed = system_time() - start;
		// Use a rolling interval average so one unusually expensive frame
		// does not cause the mesh quality to jump unnecessarily.
		fRenderTimeAccum += elapsed;
		if (++fFrameCount >= 45) {
			bigtime_t average = fRenderTimeAccum / fFrameCount;
			if (average > 22000 && fGridLevel > 0)
				--fGridLevel;
			else if (average < 11000 && fGridLevel < 2)
				++fGridLevel;
			fFrameCount = 0;
			fRenderTimeAccum = 0;
		}
		SwapBuffers();
		UnlockGL();
	}

private:
	void _SetProjection()
	{
		glViewport(0, 0, (GLsizei)fWidth, (GLsizei)fHeight);
		glMatrixMode(GL_PROJECTION);
		glLoadIdentity();
		float aspect = fHeight > 0 ? fWidth / fHeight : 1.0f;
		float halfHeight = 1.28f;
		glFrustum(-halfHeight * aspect * 0.5f, halfHeight * aspect * 0.5f,
			-halfHeight * 0.5f, halfHeight * 0.5f, 1.0, 30.0);
		glMatrixMode(GL_MODELVIEW);
	}

	void _Sphere(float radius, int slices, int stacks)
	{
		for (int j = 0; j < stacks; ++j) {
			float a0 = -0.5f * kPi + kPi * j / stacks;
			float a1 = -0.5f * kPi + kPi * (j + 1) / stacks;
			glBegin(GL_QUAD_STRIP);
			for (int i = 0; i <= slices; ++i) {
				float a = 2.0f * kPi * i / slices;
				for (int k = 0; k < 2; ++k) {
					float v = k == 0 ? a0 : a1;
					float nx = std::cos(v) * std::cos(a);
					float ny = std::sin(v);
					float nz = std::cos(v) * std::sin(a);
					glNormal3f(nx, ny, nz);
					glVertex3f(radius * nx, radius * ny, radius * nz);
				}
			}
			glEnd();
		}
	}

	void _Cylinder(float radius, float y0, float y1, float alpha)
	{
		glColor4f(0.55f, 0.72f, 1.0f, alpha);
		glBegin(GL_QUADS);
		for (int i = 0; i < 64; ++i) {
			float a0 = 2.0f * kPi * i / 64;
			float a1 = 2.0f * kPi * (i + 1) / 64;
			float c0 = std::cos(a0), s0 = std::sin(a0);
			float c1 = std::cos(a1), s1 = std::sin(a1);
			// Counter-clockwise from outside: bottom, top, top-next, bottom-next.
			glNormal3f(c0, 0, s0);
			glVertex3f(radius * c0, y0, radius * s0);
			glVertex3f(radius * c0, y1, radius * s0);
			glNormal3f(c1, 0, s1);
			glVertex3f(radius * c1, y1, radius * s1);
			glVertex3f(radius * c1, y0, radius * s1);
		}
		glEnd();
	}


	struct Point { float x, y, z; };

	float _Field(float x, float y, float z) const
	{
		float value = 0.0f;
		for (size_t i = 0; i < fBlobs.size(); ++i) {
			const Blob& b = fBlobs[i];
			float rx = b.radius * 1.25f, ry = b.radius * 1.85f;
			float rz = b.radius * 1.25f;
			float dx = (x-b.x)/rx, dy = (y-b.y)/ry, dz = (z-b.z)/rz;
			value += std::exp(-2.0f*(dx*dx + dy*dy + dz*dz));
		}
		return value;
	}

	Point _Normal(const Point& p) const
	{
		Point n = {0,0,0};
		for (size_t i = 0; i < fBlobs.size(); ++i) {
			const Blob& b = fBlobs[i];
			float rx=b.radius*1.25f, ry=b.radius*1.85f, rz=b.radius*1.25f;
			float dx=(p.x-b.x)/rx, dy=(p.y-b.y)/ry, dz=(p.z-b.z)/rz;
			float d=std::exp(-2.0f*(dx*dx+dy*dy+dz*dz));
			n.x -= 4.0f*d*(p.x-b.x)/(rx*rx);
			n.y -= 4.0f*d*(p.y-b.y)/(ry*ry);
			n.z -= 4.0f*d*(p.z-b.z)/(rz*rz);
		}
		float len=std::sqrt(n.x*n.x+n.y*n.y+n.z*n.z);
		if (len>0.00001f) { n.x/=len; n.y/=len; n.z/=len; }
		return n;
	}

	Point _Edge(const Point& a,const Point& b,float va,float vb) const
	{
		float denominator = vb - va;
		float t = std::fabs(denominator) > 0.000001f
			? (0.62f - va) / denominator : 0.5f;
		t = std::max(0.0f, std::min(1.0f, t));
		return {a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.z+(b.z-a.z)*t};
	}

	void _Triangle(const Point& a,const Point& b,const Point& c)
	{
		Point center={(a.x+b.x+c.x)/3,(a.y+b.y+c.y)/3,(a.z+b.z+c.z)/3};
		Point n=_Normal(center);
		Point ab={b.x-a.x,b.y-a.y,b.z-a.z};
		Point ac={c.x-a.x,c.y-a.y,c.z-a.z};
		float d=(ab.y*ac.z-ab.z*ac.y)*n.x+(ab.z*ac.x-ab.x*ac.z)*n.y
			+(ab.x*ac.y-ab.y*ac.x)*n.z;
		const Point& v1=a;
		const Point& v2=d<0?c:b;
		const Point& v3=d<0?b:c;
		Point n1=_Normal(v1),n2=_Normal(v2),n3=_Normal(v3);
		glNormal3f(n1.x,n1.y,n1.z); glVertex3f(v1.x,v1.y,v1.z);
		glNormal3f(n2.x,n2.y,n2.z); glVertex3f(v2.x,v2.y,v2.z);
		glNormal3f(n3.x,n3.y,n3.z); glVertex3f(v3.x,v3.y,v3.z);
	}

	void _Tetra(const Point p[4],const float v[4])
	{
		int in[4],out[4],ni=0,no=0;
		for(int i=0;i<4;i++) { if(v[i]>=0.62f) in[ni++]=i; else out[no++]=i; }
		if(ni==0||ni==4) return;
		if(ni==1) {
			_Triangle(_Edge(p[in[0]],p[out[0]],v[in[0]],v[out[0]]),
				_Edge(p[in[0]],p[out[1]],v[in[0]],v[out[1]]),
				_Edge(p[in[0]],p[out[2]],v[in[0]],v[out[2]]));
		} else if(ni==3) {
			_Triangle(_Edge(p[out[0]],p[in[0]],v[out[0]],v[in[0]]),
				_Edge(p[out[0]],p[in[2]],v[out[0]],v[in[2]]),
				_Edge(p[out[0]],p[in[1]],v[out[0]],v[in[1]]));
		} else {
			Point ac=_Edge(p[in[0]],p[out[0]],v[in[0]],v[out[0]]);
			Point ad=_Edge(p[in[0]],p[out[1]],v[in[0]],v[out[1]]);
			Point bc=_Edge(p[in[1]],p[out[0]],v[in[1]],v[out[0]]);
			Point bd=_Edge(p[in[1]],p[out[1]],v[in[1]],v[out[1]]);
			_Triangle(ac,ad,bc); _Triangle(ad,bd,bc);
		}
	}

	void _DrawMetaballs()
	{
		const int nx = 12 + fGridLevel * 6;
		const int ny = 34 + fGridLevel * 18;
		const int nz = 12 + fGridLevel * 6;
		const float x0=-0.54f,y0=-1.0f,z0=-0.54f;
		const float dx=1.08f/nx,dy=2.0f/ny,dz=1.08f/nz;
		const int tet[6][4]={{0,5,1,6},{0,1,2,6},{0,2,3,6},
			{0,3,7,6},{0,7,4,6},{0,4,5,6}};
		const int corner[8][3]={{0,0,0},{1,0,0},{1,0,1},{0,0,1},
			{0,1,0},{1,1,0},{1,1,1},{0,1,1}};
		const int sx=nx+1, sz=nz+1;
		std::vector<float> density((ny+1)*sz*sx);
		for(int iy=0;iy<=ny;iy++) for(int iz=0;iz<=nz;iz++)
			for(int ix=0;ix<=nx;ix++) {
				int index=(iy*sz+iz)*sx+ix;
				density[index]=_Field(x0+ix*dx,y0+iy*dy,z0+iz*dz);
			}
		// Slowly blend between ember, molten gold, and electric violet
		// palettes. The wax remains saturated while its emission shifts gently.
		float palette = 0.5f + 0.5f * std::sin(fTime * 0.075f);
		float ember[3] = {1.0f, 0.075f, 0.008f};
		float gold[3] = {1.0f, 0.48f, 0.025f};
		float violet[3] = {0.48f, 0.055f, 0.95f};
		float wax[3];
		for (int c = 0; c < 3; ++c) {
			float warmBlend = std::min(1.0f, palette * 2.0f);
			float coolBlend = std::max(0.0f, (palette - 0.5f) * 2.0f);
			float warmColor = ember[c] * (1.0f - warmBlend)
				+ gold[c] * warmBlend;
			wax[c] = warmColor * (1.0f - coolBlend)
				+ violet[c] * coolBlend;
		}
		GLfloat emission[] = {wax[0] * 0.24f, wax[1] * 0.12f,
			wax[2] * 0.10f, 1.0f};
		GLfloat waxSpecular[] = {0.72f, 0.48f, 0.30f, 1.0f};
		glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, emission);
		glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, waxSpecular);
		glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 48.0f);
		glColor4f(wax[0], wax[1], wax[2], 1.0f);
		glBegin(GL_TRIANGLES);
		for(int iy=0;iy<ny;iy++) for(int iz=0;iz<nz;iz++)
			for(int ix=0;ix<nx;ix++) {
				Point p[8]; float v[8];
				for(int c=0;c<8;c++) {
					int gx=ix+corner[c][0], gy=iy+corner[c][1];
					int gz=iz+corner[c][2];
					p[c]={x0+gx*dx,y0+gy*dy,z0+gz*dz};
					v[c]=density[(gy*sz+gz)*sx+gx];
				}
				for(int t=0;t<6;t++) {
					Point tp[4]; float tv[4];
					for(int k=0;k<4;k++) { tp[k]=p[tet[t][k]]; tv[k]=v[tet[t][k]]; }
					_Tetra(tp,tv);
				}
			}
		glEnd();
		GLfloat noEmission[]={0,0,0,1};
		glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, noEmission);
		GLfloat defaultSpecular[] = {0.0f, 0.0f, 0.0f, 1.0f};
		glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, defaultSpecular);
		glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 0.0f);
	}

	void _DrawJellyfish(float x, float y, float z, float scale, float phase)
	{
		float pulse = 0.5f + 0.5f * std::sin(fTime * 1.35f + phase);
		float bellWidth = 1.0f + 0.075f * pulse;
		float bellHeight = 1.0f - 0.055f * pulse;
		float hue = 0.5f + 0.5f * std::sin(fTime * 0.22f + phase);
		float cyan = 0.72f + 0.20f * hue;
		float blue = 0.82f + 0.18f * (1.0f - hue);

		glPushMatrix();
		glTranslatef(x, y + 0.055f * std::sin(fTime * 0.65f + phase), z);
		glRotatef(7.0f * std::sin(fTime * 0.42f + phase), 0.0f, 0.0f, 1.0f);
		glScalef(scale, scale, scale);

		// The bell gently contracts and expands like a swimming medusa.
		// A slight radial scallop gives its rim a softer organic silhouette.
		for (int ring = 0; ring < 10; ++ring) {
			glBegin(GL_QUAD_STRIP);
			float a0 = (kPi * 0.5f) * ring / 10.0f;
			float a1 = (kPi * 0.5f) * (ring + 1) / 10.0f;
			for (int side = 0; side <= 48; ++side) {
				float a = 2.0f * kPi * side / 48.0f;
				float scallop = 1.0f + 0.035f * std::cos(a * 8.0f + phase);
				for (int edge = 0; edge < 2; ++edge) {
					float angle = edge == 0 ? a0 : a1;
					float radius = 0.235f * std::sin(angle) * bellWidth * scallop;
					float height = 0.255f * std::cos(angle) * bellHeight;
					float glow = 0.5f + 0.5f * std::cos(angle);
					glColor4f(0.24f + 0.28f * glow,
						cyan, blue, 0.035f + 0.16f * glow);
					glVertex3f(radius * std::cos(a), height,
						radius * std::sin(a));
				}
			}
			glEnd();
		}

		// A pulsing rim makes the contraction readable even at small scale.
		glLineWidth(2.0f);
		glBegin(GL_LINE_LOOP);
		for (int i = 0; i < 64; ++i) {
			float a = 2.0f * kPi * i / 64.0f;
			float scallop = 1.0f + 0.035f * std::cos(a * 8.0f + phase);
			glColor4f(0.56f, cyan, 1.0f, 0.42f + 0.20f * pulse);
			glVertex3f(0.238f * bellWidth * scallop * std::cos(a), 0.0f,
				0.238f * bellWidth * scallop * std::sin(a));
		}
		glEnd();

		// Ten tapered, independently phased tentacles trail below the bell.
		// Their compound waves travel toward the tips rather than moving as rods.
		glLineWidth(1.35f);
		for (int strand = 0; strand < 10; ++strand) {
			float angle = 2.0f * kPi * strand / 10.0f;
			float length = 0.29f + 0.10f * (strand % 4);
			float strandPhase = phase + strand * 1.713f;
			glBegin(GL_LINE_STRIP);
			for (int step = 0; step <= 22; ++step) {
				float t = step / 22.0f;
				float wave = std::sin(fTime * 1.18f + strandPhase - t * 3.2f);
				float ripple = std::sin(fTime * 0.73f + strandPhase * 1.7f
					- t * 6.0f);
				float sway = (0.026f * wave + 0.012f * ripple) * t;
				float r = 0.125f + 0.080f * t + 0.012f * wave * t;
				float a = angle + sway * 2.0f;
				float alpha = 0.52f * (1.0f - 0.76f * t);
				glColor4f(0.32f + 0.12f * hue, cyan, 1.0f, alpha);
				glVertex3f(r * std::cos(a), -length * t,
					r * std::sin(a));
			}
			glEnd();
		}
		glLineWidth(1.0f);
		glPopMatrix();
	}

	void _DrawJellyfish()
	{
		// Keep the drifting creatures in the surrounding water, outside the
		// glass silhouette; the depth buffer naturally hides them behind wax.
		glDisable(GL_LIGHTING);
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE);
		glDepthMask(GL_FALSE);
		_DrawJellyfish(-0.91f, 0.48f + 0.13f * std::sin(fTime * 0.31f),
			-0.72f, 0.78f, 0.4f);
		_DrawJellyfish(0.91f, -0.34f + 0.16f * std::sin(fTime * 0.27f + 2.0f),
			-0.82f, 0.64f, 2.1f);
		_DrawJellyfish(-0.88f, -0.67f + 0.11f * std::sin(fTime * 0.36f + 1.0f),
			-0.95f, 0.48f, 4.0f);
		glDepthMask(GL_TRUE);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		glEnable(GL_LIGHTING);
	}

	void _Render()
	{
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
		glLoadIdentity();
		gluLookAt(0.0, 0.0, 5.4, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0);
		glRotatef(3.0f * std::sin(fTime * 0.18f), 0, 1, 0);

		GLfloat light0[] = {-2.0f, 3.0f, 4.0f, 1.0f};
		GLfloat light1[] = {2.0f, -1.0f, 2.0f, 1.0f};
		GLfloat warm[] = {1.0f, 0.35f, 0.12f, 1.0f};
		GLfloat cool[] = {0.18f, 0.28f, 1.0f, 1.0f};
		glLightfv(GL_LIGHT0, GL_POSITION, light0);
		glLightfv(GL_LIGHT0, GL_DIFFUSE, warm);
		glLightfv(GL_LIGHT1, GL_POSITION, light1);
		glLightfv(GL_LIGHT1, GL_DIFFUSE, cool);

		// Soft atmospheric halo behind the vessel.
		glDisable(GL_LIGHTING);
		glDepthMask(GL_FALSE);
		glBegin(GL_TRIANGLE_FAN);
		glColor4f(0.32f, 0.035f, 0.12f, 0.18f);
		glVertex3f(0.0f, 0.0f, -1.4f);
		for (int i = 0; i <= 64; ++i) {
			float a = 2.0f * kPi * i / 64;
			glColor4f(0.05f, 0.025f, 0.16f, 0.0f);
			glVertex3f(1.8f * std::cos(a), 1.8f * std::sin(a), -1.4f);
		}
		glEnd();
		glDepthMask(GL_TRUE);
		glEnable(GL_LIGHTING);

		// Bioluminescent jellyfish drift through the dark water around the lamp.
		_DrawJellyfish();

		// Dark metallic pedestal and cap.
		glColor4f(0.10f, 0.12f, 0.20f, 1.0f);
		GLfloat metalSpecular[] = {0.82f, 0.88f, 1.0f, 1.0f};
		glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, metalSpecular);
		glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 76.0f);
		glPushMatrix();
		glTranslatef(0, -1.12f, 0);
		glScalef(0.60f, 0.12f, 0.60f);
		_Sphere(1.0f, 40, 20);
		glPopMatrix();
		glPushMatrix();
		glTranslatef(0, 1.12f, 0);
		glScalef(0.57f, 0.10f, 0.57f);
		_Sphere(1.0f, 40, 20);
		glPopMatrix();

		// Smooth implicit wax surface: blobs merge and separate naturally.
		_DrawMetaballs();
		GLfloat noSpecular[] = {0.0f, 0.0f, 0.0f, 1.0f};
		glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, noSpecular);
		glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 0.0f);

		// Transparent glass: keep the wax visible and avoid writing a solid
		// transparent shell into the depth buffer.
		glDisable(GL_LIGHTING);
		glDepthMask(GL_FALSE);
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		glColor4f(0.52f, 0.72f, 1.0f, 0.10f);
		_Cylinder(0.56f, -1.02f, 1.02f, 0.10f);
		glLineWidth(2.0f);
		glColor4f(0.75f, 0.86f, 1.0f, 0.42f);
		glBegin(GL_LINE_STRIP);
		for (int i = 0; i <= 48; ++i) {
			float a = -0.72f + 0.22f * i / 48;
			glVertex3f(0.565f * std::cos(a), -0.90f + 1.80f * i / 48,
				0.565f * std::sin(a));
		}
		glEnd();
		glBegin(GL_LINE_STRIP);
		for (int i = 0; i <= 48; ++i) {
			float a = 2.30f + 0.18f * i / 48;
			glVertex3f(0.565f * std::cos(a), -0.90f + 1.80f * i / 48,
				0.565f * std::sin(a));
		}
		glEnd();
		// Fine vertical Fresnel-style reflections: strongest at the silhouette,
		// fading toward the center. This is a fixed-function approximation.
		glLineWidth(1.0f);
		for (int i = 0; i < 3; ++i) {
			float a = -0.92f + i * 0.10f;
			float alpha = 0.12f - i * 0.025f;
			glBegin(GL_LINE_STRIP);
			for (int j = 0; j <= 40; ++j) {
				float y = -0.94f + 1.88f * j / 40.0f;
				glColor4f(0.70f, 0.84f, 1.0f, alpha);
				glVertex3f(0.565f * std::cos(a), y, 0.565f * std::sin(a));
			}
			glEnd();
		}
		glDepthMask(GL_TRUE);
		glEnable(GL_LIGHTING);
	}

	float fTime;
	int fGridLevel;
	int fFrameCount;
	bigtime_t fRenderTimeAccum;
	float fWidth;
	float fHeight;
	std::vector<Blob> fBlobs;
};

class LavaLampSaver : public BScreenSaver {
public:
	LavaLampSaver(BMessage* archive, image_id image)
		: BScreenSaver(archive, image), fView(NULL) {}

	void StartConfig(BView* view) override
	{
		BStringView* title = new BStringView("title",
			"3D Lava Lamp — molten wax, glass and cinematic lighting");
		BLayoutBuilder::Group<>(view, B_VERTICAL, B_USE_DEFAULT_SPACING)
			.SetInsets(B_USE_DEFAULT_SPACING)
			.Add(title)
			.AddGlue();
	}

	status_t StartSaver(BView* view, bool preview) override
	{
		fView = new LavaLampView(view->Bounds());
		view->AddChild(fView);
		SetTickSize(16000);
		return B_OK;
	}

	void StopSaver() override { fView = NULL; }

	void Draw(BView*, int32) override
	{
		if (fView != NULL)
			fView->Advance();
	}

private:
	LavaLampView* fView;
};

} // namespace

extern "C" _EXPORT BScreenSaver*
instantiate_screen_saver(BMessage* archive, image_id image)
{
	return new LavaLampSaver(archive, image);
}
