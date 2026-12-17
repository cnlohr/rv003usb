// Implementation of platform specific functions in bitbang_rvswdio.h
//
// If you want the most up-to-date version of this, it will be stored in rv003usb.
//
// Copyright 2023-2024 <>< Charles Lohr, May be licensed under the MIT/x11 or
// NewBSD licenses. You choose. (Can be included in commercial and copyleft work)
// Assume 
//
// For RVBB_REMAP or default (great for QFN so you get CLKOUT optionally)
//        PC2+PC3 = SWIO (Plus 5.1k pull-up to PD2)
// Otherwise (Ideal for 8-pin SOIC, because PC4+PA1 are bound)
//        PC4+PA1 = SWIO (Plus 5.1k pull-up to PD2)
//

#if RVBB_REMAP
#define PIN_SWD_OUT PC2
#define PIN_SWD_IN  PC1
#define RVBB_TIM2   1
#define DMA_IN      DMA1_Channel7
#define DMA_OUT     DMA1_Channel2
#else
#define PIN_SWD_OUT PA1
#define PIN_SWD_IN  PC4
#define RVBB_TIM1   1
#define DMA_IN      DMA1_Channel4
#define DMA_OUT     DMA1_Channel5
#endif

#ifndef _BITBANG_RVSWDIO_CH32V003_H
#define _BITBANG_RVSWDIO_CH32V003_H

#define SWD_T1 1
#define SWD_T2 3
#define SWD_T3 5
#define SWD_T4 1

uint8_t command_buffer[64];  // to timer 1 ch 2
uint8_t reply_buffer[64];    // from timer 1 ch 4
static uint32_t buffptr = 0;

static void FinishBuffer(void);
static void IssueBuffer(void);

// (when bit0 = 32 period, TPERIOD can be as low as 48, but that is risky)
// When bit0 = 40, TPERIOD CAN work as low as 50, but that's too risky.
// Let's bump it up to 56 => Period = 1.16us, but we're a little higher
#define TPERIOD 64

static inline void Delay_Tiny_Inline( int n ) {
	asm volatile( "\
		1: \
		c.addi %[n], -1\n\
		c.bnez %[n], 1b" : [n]"+cr"(n) );
}

static void FinishBuffer(void)
{
	while( DMA_OUT->CNTR ); // For T1C2. (TX)

	// Fix the first transaction here.
#if 0
	if( 0 )
	{
		printf( "%d %d %d %d - ", (int)DMA_OUT->CNTR, (int)DMA1_Channel4->CNTR, (int)TIM1->CH4CVR, (int)TIM1->CH3CVR );
		int i;
		for( i = 0; i < 64; i++ )
		{
			printf( "%d, ", (int)reply_buffer[i] );
		}
		printf( "\n" );
	}
#endif

}

static inline void Send1BitSWIO( struct SWIOState * state )
{
	// 288-296ns low pulse. (Ideal period) - OK @ 2..15
	// Period is "technically" 166ns, but, it takes about 120ns to rise.
	command_buffer[buffptr++] = 10;
}

static inline void Send0BitSWIO( struct SWIOState * state )
{
	// 888-904ns - OK @ 32 (At TPERIOD=48) - @48 (At TPERIOD=56)
	// Oddly, also works at =20 for TPERIOD=56
	// Period is "technically" 759ns, but, it takes about 120ns to rise.
	command_buffer[buffptr++] = 36;
}

// Dummy. This implementation uses DMA to read back
static inline int ReadBitSWIO( struct SWIOState * state )
{
  return 0;
}

static void IssueBuffer(void)
{
	// Note: command_buffer[0] must be 0, so that there is no race condition with reloading.
	// this buys us time in the beginning to find the up-going events.
	command_buffer[buffptr] = 0; // Turn PWM back to high.
	command_buffer[buffptr+1] = 0; // Make sure the USART RX is read to read.

	// Reset input.
	DMA_IN->CFGR &=~DMA_CFGR1_EN;
	DMA_IN->CNTR = buffptr+2;
	DMA_IN->CFGR |= DMA_CFGR1_EN;

	// Actually run output. 
	DMA_OUT->CNTR = buffptr+2;
}

////////////////////////////////////////////////////////////////
// For SWD
////////////////////////////////////////////////////////////////

static void SendBitRVSWD( struct SWIOState * state, int val )
{
	// Assume:
	// SWD is in indeterminte state.
	// SWC is HIGH
	funDigitalWrite( PIN_SWCLK, 0 );
	if( val )
	{
		funDigitalWrite( PIN_SWD_OUT, 1 );
	}
	else
	{
		funDigitalWrite( PIN_SWD_OUT, 0 );
	}
	funPinMode( PIN_SWD_OUT, GPIO_CFGLR_OUT_10Mhz_OD );
	Delay_Tiny_Inline(state->t1coeff);
	funDigitalWrite( PIN_SWCLK, 1 );
	Delay_Tiny_Inline(state->t1coeff);
}

static int ReadBitRVSWD( struct SWIOState * state )
{
	funPinMode( PIN_SWD_OUT, GPIO_CFGLR_IN_FLOAT );
	// funDigitalWrite( PIN_SWD_OUT, 1 );
	funDigitalWrite( PIN_SWCLK, 0 );
	Delay_Tiny_Inline(state->t1coeff);
	int r = !!(funDigitalRead( PIN_SWD_IN ));
	funDigitalWrite( PIN_SWCLK, 1 );
	Delay_Tiny_Inline(state->t1coeff);
	return r;
}

static void SWDStop( struct SWIOState * state )
{
	funDigitalWrite( PIN_SWCLK, 0 );
	Delay_Tiny_Inline(state->t1coeff);
	funDigitalWrite( PIN_SWD_OUT, 0 );
	funPinMode( PIN_SWD_OUT, GPIO_CFGLR_OUT_50Mhz_PP );
	Delay_Tiny_Inline(state->t1coeff);
	funDigitalWrite( PIN_SWCLK, 1 );
	Delay_Tiny_Inline(state->t1coeff);
	funDigitalWrite( PIN_SWD_OUT, 1 );

	Delay_Us(2); // Sometimes 2 is too short.
}

static void RVFinishRegop( struct SWIOState * state )
{
	ReadBitRVSWD( state ); // ???
	ReadBitRVSWD( state ); // ???
	ReadBitRVSWD( state ); // ???
	SendBitRVSWD( state, 1 ); // 0 for register, 1 for value
	SendBitRVSWD( state, 0 ); // ??? Seems to have something to do with halting?

	SWDStop( state );
}

#if defined(OLD_SWD_SUPPORT) && OLD_SWD_SUPPORT
static void SWDWakeUP( struct SWIOState * state )
{
	Delay_Tiny_Inline(SWD_T4);
	for (int i = 0; i < 100; i++) {
		funDigitalWrite( PIN_SWCLK, 0 );
		Delay_Tiny_Inline(state->t1coeff);
		funDigitalWrite( PIN_SWCLK, 1 );
		Delay_Tiny_Inline(state->t1coeff);
	}

	SWDStop( state );
}

static void SWDLongOP( struct SWIOState * state, uint8_t reg, uint32_t * value, uint8_t op )
{
	uint32_t mask;
	// Start
	funDigitalWrite( PIN_SWD_OUT, 0 );
	Delay_Tiny_Inline(SWD_T4);

	for( mask = 1<<6; mask; mask >>= 1 )
	{
		int v = !!(reg & mask);
		SendBitRVSWD( state, v );
	}
	for( mask = 1<<31; mask; mask >>= 1 )
	{
		int v = !!(*value & mask);
		SendBitRVSWD( state, v );
	}

	SendBitRVSWD( state, op&2 );
	SendBitRVSWD( state, op&1 );
	// SendBitRVSWD( state, 0 ); // Parity is always 0
	ReadBitRVSWD( state );

	for( int i = 0; i < 7; i++ )
	{
		ReadBitRVSWD( state );
	}

	uint32_t rval = 0;
	for( int i = 0; i < 32; i++ )
	{
		rval <<= 1;
		int r = ReadBitRVSWD( state );
		if( r == 1 ) rval |= 1;
	}

	ReadBitRVSWD( state );
	ReadBitRVSWD( state );

	if ( op == 2 ) ReadBitRVSWD( state );
	else SendBitRVSWD( state, 1 );

	SWDStop( state );

	if ( op == 1 ) memcpy( value, &rval, 4 );
}
#endif

static void MCFWriteReg32( struct SWIOState * state, uint8_t command, uint32_t value )
{
	if( state->opmode == 1 )
	{
		buffptr = 1;
		//printf( "WRITEREG: %02x %08x\n", command, value );
		Send1BitSWIO( state );
		uint32_t mask;
		for( mask = 1<<6; mask; mask >>= 1 )
		{
			if( command & mask )
				Send1BitSWIO( state );
			else
				Send0BitSWIO( state );
		}
		Send1BitSWIO( state );
		for( mask = 1<<31; mask; mask >>= 1 )
		{
			if( value & mask )
				Send1BitSWIO( state );
			else
				Send0BitSWIO( state );
		}

		IssueBuffer();
		FinishBuffer();
	}
	else if( state->opmode == 2 )
	{
		uint32_t mask;
		funDigitalWrite( PIN_SWD_OUT, 0 );
		Delay_Tiny_Inline(state->t1coeff);
		int parity = 1;
		for( mask = 1<<6; mask; mask >>= 1 )
		{
			int v = !!(command & mask);
			parity ^= v;
			SendBitRVSWD( state, v );
		}
		SendBitRVSWD( state, 1 ); // Write = Set high
		SendBitRVSWD( state, parity );
		ReadBitRVSWD( state ); // ???
		ReadBitRVSWD( state ); // Seems only need to be set for first transaction (We are ignoring that though)
		ReadBitRVSWD( state ); // ???
		SendBitRVSWD( state, 0 ); // 0 for register, 1 for value.
		SendBitRVSWD( state, 0 ); // ???  Seems to have something to do with halting.

		parity = 0;
		for( mask = 1<<31; mask; mask >>= 1 )
		{
			int v = !!(value & mask);
			parity ^= v;
			SendBitRVSWD( state, v );
		}
		SendBitRVSWD( state, parity );
		RVFinishRegop( state );
	}
#if defined(OLD_SWD_SUPPORT) && OLD_SWD_SUPPORT
	else if( state->opmode == 3 )
	{
		uint32_t data = value;
		SWDLongOP( state, command, &data, 2 );
	}
#endif
}

// returns 0 if no error, otherwise error.
static int MCFReadReg32( struct SWIOState * state, uint8_t command, uint32_t * value )
{
	if( state->opmode == 1 )
	{
		buffptr = 1;
		Send1BitSWIO( state );
		uint32_t mask;
		for( mask = 1<<6; mask; mask >>= 1 )
		{
			if( command & mask )
				Send1BitSWIO( state );
			else
				Send0BitSWIO( state );
		}
		Send0BitSWIO( state );
		int i;
		for( i = 0; i < 34; i++ )
		{
			Send1BitSWIO( state );
		}

		IssueBuffer();
		FinishBuffer();

		// Need to wait one more bit time.
		Delay_Us(1);

		if( DMA_IN->CNTR != 3 )
		{
			FUN_PRINTF_DEBUG( "RVR EXCEPT: %08x\n", (int)DMA_IN->CNTR );
			return -1;
		}

/*			for( i = 0; i < 48; i++ )
			{
				printf( "%d ", reply_buffer[i] );
			}
			printf( "\n" ); */
		uint32_t rv = 0;

		for( i = 9; i < 41; i++ )
		{
			// 11 to 48 for extremes.  Pick a middleground shifted smaller.
			// For slackier systems, the bottom end can move upward.
			// It is not unusual to see it go as high as 17 or 18.
			// This is the "length of the low pulse"
			rv = (rv << 1) | (reply_buffer[i] < 28);
			//printf( "%d ", (int)reply_buffer[i] );  Do this to check for sane values to compare against.
		}
		//printf( "RVR: %2x %08x\n", command, rv );
		memcpy( value, &rv, 4 );
	}
	else if( state->opmode == 2 )
	{
		int mask;
		funDigitalWrite( PIN_SWD_OUT, 0 );
		Delay_Tiny_Inline(state->t1coeff);
		int parity = 0;
		for( mask = 1<<6; mask; mask >>= 1 )
		{
			int v = !!(command & mask);
			parity ^= v;
			SendBitRVSWD( state, v );
		}
		SendBitRVSWD( state, 0 ); // Read = Set low
		SendBitRVSWD( state, parity );
		ReadBitRVSWD( state ); // ???
		ReadBitRVSWD( state ); // ???
		ReadBitRVSWD( state ); // ???
		SendBitRVSWD( state, 0 ); // 0 for register, 1 for value
		SendBitRVSWD( state, 0 ); // ??? Seems to have something to do with halting?


		uint32_t rval = 0;
		int i;
		parity = 0;
		for( i = 0; i < 32; i++ )
		{
			rval <<= 1;
			int r = ReadBitRVSWD( state );
			if( r == 1 )
			{
				rval |= 1;
				parity ^= 1;
			}
			if( r == 2 )
			{
				RVFinishRegop( state );
				return -1;
			}
		}
		memcpy( value, &rval, 4 );

		if( ReadBitRVSWD( state ) != parity )
		{
			//FUN_PRINTF_DEBUG( "Parity Failed\n" );
			RVFinishRegop( state );
			return -1;
		}
		RVFinishRegop( state );
	}
	#if defined(OLD_SWD_SUPPORT) && OLD_SWD_SUPPORT
	else if( state->opmode == 3 )
	{
		uint32_t reply = 0;
		SWDLongOP( state, command, &reply, 1 );
		*value = reply;
	}
#endif
	return 0;
}

void ConfigureIOForRVSWD( struct SWIOState * state )
{
	funDigitalWrite( PIN_SWCLK, 1 );
	funPinMode( PIN_SWCLK, GPIO_CFGLR_OUT_10Mhz_PP );
	funDigitalWrite( PIN_SWD_OUT, 1 );
	funPinMode( PIN_SWD_OUT, GPIO_CFGLR_OUT_10Mhz_PP );
	// funDigitalWrite( PIN_SWD_IN, 1 );
	funPinMode( PIN_SWD_IN, GPIO_CFGLR_IN_FLOAT );
}

void ConfigureIOForRVSWIO( struct SWIOState * state )
{
	// Enable GPIOC, GPIOD and TIM1, as wel as DMA
	#if RVBB_TIM2
	RCC->APB1PCENR |= RCC_APB1Periph_TIM2;
	#elif RVBB_TIM1
	RCC->APB2PCENR |= RCC_APB2Periph_TIM1;
	#else
	#error Impossible configuration.
	#endif
	RCC->APB2PCENR |= RCC_APB2Periph_AFIO;
	RCC->AHBPCENR |= RCC_AHBPeriph_DMA1;

	funDigitalWrite( PIN_SWD_OUT, 1 );
	funDigitalWrite( PIN_SWD_IN, 1 );

	// Now, PA1 and PC4 are hard connected.

	funPinMode( PIN_SWD_OUT, GPIO_CFGLR_OUT_10Mhz_AF_OD ); // Timer Channel 4
	funPinMode( PIN_SWD_IN, GPIO_CFGLR_IN_PUPD );          // Timer Channel 2

#if RVBB_TIM2
	AFIO->PCFR1 |= AFIO_PCFR1_TIM2_REMAP_PARTIALREMAP1;

	// SMCFGR: default clk input is CK_INT
	// set TIM1 clock prescaler divider 
	TIM2->PSC = 0x0000;
	// set PWM total cycle width
	TIM2->ATRLR = TPERIOD;

	TIM2->CH2CVR = 0; // Release output (Allow it to be high)

	// CH2 Mode is output, PWM1 (CC1S = 00, OC1M = 110)
	TIM2->CHCTLR1 = TIM_OC2M_2 | TIM_OC2M_1 | TIM_OC2PE;
	TIM2->CHCTLR2 = TIM_CC4S_0;  // CH4 in, can't add glitch filter otherwise it delays the next event.

	// Enable CH4 output, positive pol
	TIM2->CCER = TIM_CC2E | TIM_CC2P | TIM_CC4E | TIM_CC3E;

	// No MOE on TIM2.
	//TIM2->BDTR = TIM_MOE;

	// initialize counter
	TIM2->SWEVGR = TIM_UG;

	// Enable TIM2
	TIM2->CTLR1 = TIM_ARPE | TIM_CEN;
	TIM2->DMAINTENR = TIM_CC4DE | TIM_UDE; // Enable DMA motion.
	TIM2->CTLR1 |= TIM_URS;   // Trigger DMA on overflow ONLY.
	DMA_IN->PADDR = (uint32_t)&TIM2->CH4CVR; // Input
	DMA_OUT->PADDR = (uint32_t)&TIM2->CH2CVR; // Output

#elif RVBB_TIM1
	// SMCFGR: default clk input is CK_INT
	// set TIM1 clock prescaler divider 
	TIM1->PSC = 0x0000;
	// set PWM total cycle width
	TIM1->ATRLR = TPERIOD;

	TIM1->CH2CVR = 0; // Release output (Allow it to be high)

	// CH2 Mode is output, PWM1 (CC1S = 00, OC1M = 110)
	TIM1->CHCTLR1 = TIM_OC2M_2 | TIM_OC2M_1 | TIM_OC2PE;
	TIM1->CHCTLR2 = TIM_CC4S_0;  // CH4 in, can't add glitch filter otherwise it delays the next event.

	// Enable CH4 output, positive pol
	TIM1->CCER = TIM_CC2E | TIM_CC2P | TIM_CC4E | TIM_CC3E;

	// Enable TIM1 outputs
	TIM1->BDTR = TIM_MOE;
	
	// initialize counter
	TIM1->SWEVGR = TIM_UG;

	// Enable TIM2
	TIM1->CTLR1 = TIM_ARPE | TIM_CEN;
	TIM1->DMAINTENR = TIM_CC4DE | TIM_UDE; // Enable DMA motion.
	TIM1->CTLR1 |= TIM_URS;   // Trigger DMA on overflow ONLY.
	DMA_IN->PADDR = (uint32_t)&TIM1->CH4CVR; // Input
	DMA_OUT->PADDR = (uint32_t)&TIM1->CH2CVR; // Output
#endif

	//TIM1_UP
	DMA_OUT->MADDR = (uint32_t)command_buffer;
	DMA_OUT->CFGR = 
		DMA_CFGR1_DIR     |                  // MEM2PERIPHERAL
		0                 |                  // Low priority.
		0                 |                  // 8-bit memory
		DMA_CFGR1_PSIZE_0                 |  // 16-bit peripheral
		DMA_CFGR1_MINC    |                  // Increase memory.
		0                 |                  // NOT Circular mode.
		0                 |                  // NO Half-trigger
		0                 |                  // NO Whole-trigger
		DMA_CFGR1_EN;                        // Enable

	// TIM1_TRIG/TIM1_COM/TIM1_CH4
	DMA_IN->MADDR = (uint32_t)reply_buffer;
	DMA_IN->CFGR = 
		0                 |                  // PERIPHERAL to MEMORY
		0                 |                  // Low priority.
		0                 |                  // 8-bit memory
		DMA_CFGR1_PSIZE_0                 |                  // 16-bit peripheral
		DMA_CFGR1_MINC    |                  // Increase memory.
		0                 |                  // NOT Circular mode.
		0                 |                  // NO Half-trigger
		0                 |                  // NO Whole-trigger
		DMA_CFGR1_EN;                        // Enable

}

static void SetProtocolSpeed( struct SWIOState * state, enum ProtocolSpeed speed )
{
	switch( speed )
	{
		case PROTOCOL_SPEED_DEFAULT:
			state->t1coeff = SWD_T1;
			break;

		case PROTOCOL_SPEED_MEDIUM:
			state->t1coeff = SWD_T2;
			break;

		case PROTOCOL_SPEED_CUSTOM:
		case PROTOCOL_SPEED_LOW:
			state->t1coeff = SWD_T3;
			break;
	}
	state->protocol_speed = speed;
}

#endif
