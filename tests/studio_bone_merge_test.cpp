// Link against one client's StudioModelRenderer.cpp and studio_util.cpp.
// Compare both transform streams with a full pose and a linear name search.
#include "hud.h"
#include "cl_util.h"
#include "const.h"
#include "com_model.h"
#include "studio.h"
#include "entity_state.h"
#include "cl_entity.h"
#include "dlight.h"
#include "triangleapi.h"
#include "studio_util.h"
#include "r_studioint.h"
#include "StudioModelRenderer.h"

#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

cl_enginefunc_t gEngfuncs;
extern engine_studio_api_t IEngineStudio;

// Other virtual draw methods reference these hooks. No engine should be called
// during the synthetic merge except for the hardware/software selection.
void VectorInverse( float * ) { abort(); }
void VectorScale( const float *, float, float * ) { abort(); }
float Length( const float * ) { abort(); }
static int hardware;
static int IsHardware() { return hardware; }

typedef float Matrix[3][4];

class Probe : public CStudioModelRenderer
{
public:
	int loads = 0, positions = 0, rotations = 0;

	mstudioanim_t *StudioGetAnim( model_t *model, mstudioseqdesc_t *seq ) override
	{
		++loads;
		return CStudioModelRenderer::StudioGetAnim( model, seq );
	}

	void StudioCalcBoneQuaterion( int frame, float s, mstudiobone_t *b, mstudioanim_t *a, float *adj, float *q ) override
	{
		++rotations;
		CStudioModelRenderer::StudioCalcBoneQuaterion( frame, s, b, a, adj, q );
	}

	void StudioCalcBonePosition( int frame, float s, mstudiobone_t *b, mstudioanim_t *a, float *adj, float *p ) override
	{
		++positions;
		CStudioModelRenderer::StudioCalcBonePosition( frame, s, b, a, adj, p );
	}

	void StudioFxTransform( cl_entity_t *, float transform[3][4] ) override
	{
		transform[0][3] += 0.25f;
	}
};

struct Model
{
	studiohdr_t header;
	mstudiobone_t bones[MAXSTUDIOBONES];
	mstudioseqdesc_t seq;
	mstudioanim_t anim[MAXSTUDIOBONES];
	mstudioanimvalue_t samples[MAXSTUDIOBONES][3];
};

static void Identity( Matrix &m, float x )
{
	memset( m, 0, sizeof( m ) );
	m[0][0] = m[1][1] = m[2][2] = 1.0f;
	m[0][3] = x;
}

static int Reference( Probe &r, Model &model, Matrix *geometry, Matrix *light )
{
	float pos[MAXSTUDIOBONES][3];
	vec4_t q[MAXSTUDIOBONES];
	r.StudioCalcRotations( pos, q, &model.seq, model.anim, r.StudioEstimateFrame( &model.seq ) );

	int local = 0;
	for ( int i = 0; i < model.header.numbones; ++i )
	{
		const mstudiobone_t &bone = model.bones[i];
		int j = 0;
		while ( j < r.m_nCachedBones && _strnicmp( bone.name, r.m_nCachedBoneNames[j], sizeof( bone.name ) ) )
			++j;

		if ( j < r.m_nCachedBones )
		{
			MatrixCopy( r.m_rgCachedBoneTransform[j], geometry[i] );
			MatrixCopy( r.m_rgCachedLightTransform[j], light[i] );
			continue;
		}

		++local;
		Matrix m;
		QuaternionMatrix( q[i], m );
		for ( int axis = 0; axis < 3; ++axis )
			m[axis][3] = pos[i][axis];

		if ( bone.parent < 0 )
		{
			ConcatTransforms( hardware ? *r.m_protationmatrix : *r.m_paliastransform, m, geometry[i] );
			ConcatTransforms( *r.m_protationmatrix, m, light[i] );
			r.StudioFxTransform( r.m_pCurrentEntity, geometry[i] );
		}
		else
		{
			ConcatTransforms( geometry[bone.parent], m, geometry[i] );
			ConcatTransforms( light[bone.parent], m, light[i] );
		}
	}
	return local;
}

static int Check( Probe &r, Model &model, int n, int mode )
{
	Matrix expected[MAXSTUDIOBONES], expectedLight[MAXSTUDIOBONES];
	Matrix geometry[MAXSTUDIOBONES], light[MAXSTUDIOBONES], world, view;
	Identity( world, 8 );
	Identity( view, -16 );
	r.m_protationmatrix = &world;
	r.m_paliastransform = &view;
	r.m_pbonetransform = &geometry;
	r.m_plighttransform = &light;
	r.m_pStudioHeader = &model.header;

	// Save a new pose at the same address. Duplicate names must pick bone 0.
	const int saved = mode == 0 ? 0 : mode == 6 ? MAXSTUDIOBONES : mode == 7 ? 2 : n;
	model.header.numbones = saved;
	for ( int i = 0; i < saved; ++i )
	{
		sprintf_s( model.bones[i].name, "Joint_%03d", mode == 4 && i == saved - 1 ? 0 : i );
		if ( mode == 8 )
			model.bones[i].name[0] = '@';
		if ( mode == 9 )
			model.bones[i].name[0] = (char)0xe9;
		Identity( geometry[i], float( 100 * mode + i ) );
		Identity( light[i], float( -100 * mode - i - 1 ) );
	}
	r.StudioSaveBones();

	model.header.numbones = n;
	model.seq.motionbone = n / 2;
	model.seq.motiontype = STUDIO_X | STUDIO_LY;
	for ( int i = 0; i < n; ++i )
	{
		mstudiobone_t &b = model.bones[i];
		// Reverse order, alternate linked and local parents, then force
		// duplicate, all-missing, unequal-size, collision and non-ASCII cases.
		bool linked = mode != 5;
		if ( mode == 2 || mode == 3 )
			linked = (i & 1) == (mode & 1);
		sprintf_s( b.name, linked ? "jOINT_%03d" : "Other_%03d", n - 1 - i );
		if ( mode == 8 )
			b.name[0] = (i & 1) ? '@' : '`'; // Same bucket, different names.
		if ( mode == 9 )
			b.name[0] = (char)0xe9;
		b.parent = i ? (i - 1) / 2 : -1;
		for ( int j = 0; j < 6; ++j )
			b.bonecontroller[j] = -1;
		b.value[0] = 1 + float( i );
		b.value[5] = 0.01f * i;
		b.scale[1] = 0.25f;
		model.anim[i].offset[1] = (unsigned short)((byte *)model.samples[i] - (byte *)&model.anim[i]);
		model.samples[i][0].num.total = model.samples[i][0].num.valid = 2;
		model.samples[i][1].value = (short)i;
		model.samples[i][2].value = (short)(i + 4);
	}

	const int local = Reference( r, model, expected, expectedLight );
	memset( geometry, 0xA5, sizeof( geometry ) );
	memset( light, 0xA5, sizeof( light ) );
	r.loads = r.rotations = r.positions = 0;
	r.StudioMergeBones( NULL );
	if ( memcmp( geometry, expected, n * sizeof( Matrix ) ) ||
		 memcmp( light, expectedLight, n * sizeof( Matrix ) ) )
		return 1;
	if ( r.rotations != local || r.positions != local || r.loads != (local != 0) )
		return 2;
	return 0;
}

static bool CheckBounds( Probe &r, Model &model )
{
	Matrix geometry[MAXSTUDIOBONES], light[MAXSTUDIOBONES];
	r.m_pbonetransform = &geometry;
	r.m_plighttransform = &light;
	r.m_pStudioHeader = &model.header;
	model.header.numbones = MAXSTUDIOBONES + 1;
	r.StudioSaveBones();
	if ( r.m_nCachedBones != 0 )
		return false;

	// A fixed-width field with no terminator must never read the next field.
	model.header.numbones = 1;
	memset( model.bones[0].name, 'A', sizeof( model.bones[0].name ) );
	Identity( geometry[0], 7 );
	Identity( light[0], 11 );
	r.StudioSaveBones();
	model.bones[0].parent = -1;
	memset( model.bones[0].name, 'a', sizeof( model.bones[0].name ) );
	Identity( geometry[0], 0 );
	Identity( light[0], 0 );
	r.loads = 0;
	r.StudioMergeBones( NULL );
	return !r.loads && geometry[0][0][3] == 7 && light[0][0][3] == 11;
}

int main()
{
	Probe r;
	Model model = {};
	cl_entity_t entity = {};
	entity.curstate.frame = 128;
	r.m_pCurrentEntity = &entity;
	r.m_fDoInterp = 0;
	model.header.numseq = 1;
	model.header.boneindex = offsetof( Model, bones );
	model.header.seqindex = offsetof( Model, seq );
	model.seq.animindex = offsetof( Model, anim );
	model.seq.numframes = 2;
	IEngineStudio.IsHardware = IsHardware;

	int cases = 0;
	for ( hardware = 0; hardware <= 1; ++hardware )
	for ( int n = 1; n <= MAXSTUDIOBONES; ++n )
	for ( int mode = 0; mode <= 9; ++mode )
	{
		int error = Check( r, model, n, mode );
		if ( error )
		{
			printf( "FAIL hardware=%d bones=%d mode=%d error=%d\n", hardware, n, mode, error );
			return error;
		}
		++cases;
	}
	if ( !CheckBounds( r, model ) )
		return 3;
	printf( "PASS %d merges, both matrix streams and pose call counts\n", cases );
	return 0;
}
