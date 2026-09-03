#ifndef XSANITY_TELEMETRY_H
#define XSANITY_TELEMETRY_H

#include <stdint.h>

#define XS_TELEMETRY_MAGIC			0xA5
#define XS_TELEMETRY_VERSION		1

#define XS_FRAME_TICK				1
#define XS_FRAME_SONG_START			2
#define XS_FRAME_SONG_END			3
#define XS_FRAME_SCORE				4
#define XS_FRAME_MOTION				5
#define XS_FRAME_BPM_CHANGE			6
#define XS_FRAME_MODS				7
#define XS_FRAME_SONG_SELECTED		8
#define XS_FRAME_SCREEN				9

#define XS_MOTION_FREEZE			0x01
#define XS_MOTION_DELAY				0x02
#define XS_MOTION_WARP				0x04
#define XS_MOTION_LIGHTS_VALID		0x08

#define XS_LIGHT_MARQUEE_UP_LEFT	0x01
#define XS_LIGHT_MARQUEE_UP_RIGHT	0x02
#define XS_LIGHT_MARQUEE_LR_LEFT	0x04
#define XS_LIGHT_MARQUEE_LR_RIGHT	0x08
#define XS_LIGHT_BASS_LEFT			0x10
#define XS_LIGHT_BASS_RIGHT			0x20

#define XS_STATE_IDLE				0
#define XS_STATE_SELECT				1
#define XS_STATE_GAMEPLAY			2
#define XS_STATE_EVALUATION			3

#define XS_GRADE_SSSPLUS			0
#define XS_GRADE_SSS				1
#define XS_GRADE_SSPLUS				2
#define XS_GRADE_SS					3
#define XS_GRADE_SPLUS				4
#define XS_GRADE_S					5
#define XS_GRADE_AAAPLUS			6
#define XS_GRADE_AAA				7
#define XS_GRADE_AAPLUS				8
#define XS_GRADE_AA					9
#define XS_GRADE_APLUS				10
#define XS_GRADE_A					11
#define XS_GRADE_B					12
#define XS_GRADE_C					13
#define XS_GRADE_D					14
#define XS_GRADE_F					15
#define XS_GRADE_NONE				255

#pragma pack(push,1)

typedef struct
{
	uint8_t		magic;
	uint8_t		version;
	uint8_t		type;
	uint8_t		seq;
	uint32_t	music_ms;
	uint32_t	score;
	uint16_t	bpm_x100;
	uint16_t	combo;
	uint8_t		state;
	uint8_t		grade;
	uint8_t		player;
	uint8_t		crc8;
} XsTelemetryTick;

typedef struct
{
	uint8_t		magic;
	uint8_t		version;
	uint8_t		type;
	uint8_t		seq;
	uint16_t	length;
} XsTelemetryEventHeader;

typedef struct
{
	int32_t		beat_x1000;
	int32_t		light_beat_x1000;
	uint8_t		flags;
	uint8_t		lights;
	uint8_t		player_count;
} XsTelemetryMotionHeader;

typedef struct
{
	uint8_t		player;
	uint16_t	scroll_x1000;
	uint8_t		cmod;
} XsTelemetryMotionPlayer;

typedef struct
{
	uint16_t	bpm_x100;
	int32_t		beat_x1000;
	uint32_t	music_ms;
} XsTelemetryBpmChange;

typedef struct
{
	uint32_t	score;
	uint16_t	percent_x100;
	uint16_t	perfect;
	uint16_t	great;
	uint16_t	good;
	uint16_t	bad;
	uint16_t	miss;
	uint16_t	max_combo;
	uint8_t		grade;
	uint8_t		failed;
	uint8_t		player;
} XsTelemetryScore;

#pragma pack(pop)

static inline uint8_t XsTelemetryCrc8( const uint8_t *data, uint16_t len )
{
	uint8_t crc = 0;
	uint16_t i;
	for( i = 0; i < len; i++ )
	{
		uint8_t inbyte = data[i];
		uint8_t j;
		for( j = 0; j < 8; j++ )
		{
			uint8_t mix = (uint8_t)((crc ^ inbyte) & 0x01);
			crc >>= 1;
			if( mix )
				crc ^= 0x8C;
			inbyte >>= 1;
		}
	}
	return crc;
}

#ifdef __cplusplus
static_assert( sizeof(XsTelemetryTick) == 20, "XsTelemetryTick must stay 20 bytes" );
static_assert( sizeof(XsTelemetryEventHeader) == 6, "XsTelemetryEventHeader must stay 6 bytes" );
static_assert( sizeof(XsTelemetryMotionHeader) == 11, "XsTelemetryMotionHeader must stay 11 bytes" );
static_assert( sizeof(XsTelemetryMotionPlayer) == 4, "XsTelemetryMotionPlayer must stay 4 bytes" );
static_assert( sizeof(XsTelemetryBpmChange) == 10, "XsTelemetryBpmChange must stay 10 bytes" );
static_assert( sizeof(XsTelemetryScore) == 21, "XsTelemetryScore must stay 21 bytes" );
#endif

#endif
