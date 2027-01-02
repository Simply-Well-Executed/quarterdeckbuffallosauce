// Resolve an attached model's bones against the current saved pose. The name
// index lives for one merge only and retains no model or matrix pointers.
#ifndef STUDIO_BONE_MERGE_H
#define STUDIO_BONE_MERGE_H

#include <string.h>

class StudioBoneMergeMap
{
public:
	// A negative source means this bone needs its own local animation.
	int source[MAXSTUDIOBONES];

	// Both counts are bounded by MAXSTUDIOBONES in the renderer.
	int Build( const char saved[][32], int savedCount, const mstudiobone_t *bones, int count )
	{
		// With a handful of bones, disjoint name prefixes often rule out the
		// entire merge. Only skip when no pair could compare equal.
		if ( !savedCount || (savedCount <= 8 && count <= 8 &&
			 !MayShareInitial( saved, savedCount, bones, count )) )
		{
			memset( source, -1, count * sizeof( source[0] ) );
			return 0;
		}

		// The 128 bone indices fit in one byte. 255 ends a candidate chain.
		static_assert( MAXSTUDIOBONES <= 255, "Bone index needs a wider type" );
		unsigned char first[256];
		unsigned char next[MAXSTUDIOBONES];

		// Avoid setting up the index for small skeletons or a few lookups.
		bool indexed = savedCount > 2 && count > 2;
		if ( indexed )
		{
			memset( first, 255, sizeof( first ) );
			// Prepend in reverse order so duplicate names still pick the first bone.
			for ( int j = savedCount - 1; j >= 0; --j )
			{
				const int bucket = Bucket( saved[j] );
				if ( bucket < 0 )
				{
					indexed = false;
					break;
				}
				next[j] = first[bucket];
				first[bucket] = (unsigned char)j;
			}
		}

		int matched = 0;
		for ( int i = 0; i < count; ++i )
		{
			const int bucket = indexed ? Bucket( bones[i].name ) : -1;
			int j = bucket < 0 ? 0 : first[bucket];
			source[i] = -1;
			while ( j < savedCount )
			{
				// Buckets only select candidates. Always compare the actual name.
				if ( !_strnicmp( bones[i].name, saved[j], sizeof( bones[i].name ) ) )
				{
					source[i] = j;
					++matched;
					break;
				}
				j = bucket < 0 ? j + 1 : next[j];
			}
		}
		return matched;
	}

private:
	static bool MayShareInitial( const char saved[][32], int savedCount, const mstudiobone_t *bones, int count )
	{
		// ASCII upper/lowercase letters have the same low five bits.
		unsigned mask = 0;
		for ( int j = 0; j < savedCount; ++j )
		{
			const unsigned char c = (unsigned char)saved[j][0];
			if ( c >= 128 )
				return true;
			mask |= 1u << (c & 31);
		}
		for ( int i = 0; i < count; ++i )
		{
			const unsigned char c = (unsigned char)bones[i].name[0];
			if ( c >= 128 || (mask & (1u << (c & 31))) )
				return true;
		}
		return false;
	}

	static int Bucket( const char (&name)[32] )
	{
		unsigned hash = 0;
		for ( unsigned i = 0; i < sizeof( name ) && name[i]; ++i )
		{
			const unsigned char c = (unsigned char)name[i];
			// Use the original locale-aware search for non-ASCII names. For
			// ASCII, ignoring the case bit may add collisions but cannot lose a match.
			if ( c >= 128 )
				return -1;
			hash = (hash * 33u + (c | 0x20u)) & 255u;
		}
		return (int)hash;
	}
};

#endif // STUDIO_BONE_MERGE_H
