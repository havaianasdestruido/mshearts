/***************************************************************************/
/**                  Microsoft Windows                                    **/
/**            Copyright(c) Microsoft Corp., 1991, 1992                   **/
/***************************************************************************/

/****************************************************************************

computer.cpp

keithmo

****************************************************************************/

#include "hearts.h"

#include "main.h"
#include "resource.h"


//
//  Static members.
//

//
//  This array is used to prioritize the search for cards
//  to pass.  This basically maps the irritating A-K ordering
//  used by CARDS.DLL into a more appropriate 2-A ordering.
//

int computer :: _VectorPriority[13] =
	{
	    VECTOR_ACE,
	    VECTOR_KING,
	    VECTOR_QUEEN,
	    VECTOR_JACK,
	    VECTOR_10,
	    VECTOR_9,
	    VECTOR_8,
	    VECTOR_7,
	    VECTOR_6,
	    VECTOR_5,
	    VECTOR_4,
	    VECTOR_3,
	    VECTOR_2
	};

//
//  _VectorPriority[] is ordered by descending card value, so the bit at
//  index m corresponds to the value below.  _VectorPriority[m] is exactly
//  (1 << _PriorityValue[m]).  Must be kept in sync with _VectorPriority[].
//

static const int _PriorityValue[13] =
	{
	    ACE,
	    KING,
	    QUEEN,
	    10,
	    9,
	    8,
	    7,
	    6,
	    5,
	    4,
	    3,
	    2,
	    1
	};

//
//  This array is used to prioritize the card suits.
//

int computer :: _SuitPriority[4] =
    {
	INDEX_HEARTS,
	INDEX_SPADES,
	INDEX_DIAMONDS,
	INDEX_CLUBS
    };


/****************************************************************************

computer constructor

****************************************************************************/
computer :: computer(int n) : player(n, n)
{
    CString newname;
    TCHAR    buf[MAXNAMELENGTH+1];

    *buf = '\0';
    RegEntry    Reg(szRegPath);
    Reg.GetString(regvalPName[n-1], buf, sizeof(buf));
    newname = buf;

    if (newname.IsEmpty())
        newname.LoadString(IDS_P1NAME + n - 1);

    CClientDC dc(::pMainWnd);
    SetName(newname, dc);
    
}   // computer :: computer


/****************************************************************************

Keith:  Make sure you Select(TRUE) cards you select, and
        SetMode(DONE_SELECTING) before you return.

****************************************************************************/
void computer :: SelectCardsToPass()
{
    //
    //  This will hold the total number of cards that
    //  have been passed.
    //
    
    int cPassed = 0;
    int i;
    int nSuit;
    
    //
    //  First we must build our database.
    //

    ComputeVectors();

    //
    //  Priority 1:  Lose the Queen, King, and Ace of Spades.
    //

    PassCardsInVector( QuerySpadesVector() & QKA_CARDS,
		       INDEX_SPADES,
		       &cPassed );

    //
    //  Priority 2:  Lose the Jack, Queen, King, and Ace of Hearts.
    //

    PassCardsInVector( QueryHeartsVector() & JQKA_CARDS,
		       INDEX_HEARTS,
		       &cPassed );

    //
    //  Priority 3:  Pass any high cards not accompanied by two or
    //		     more low cards.
    //

    for( i = 0 ; ( i < 4 ) && ( cPassed < 3 ) ; i++ )
    {
	nSuit = _SuitPriority[i];

	if( nSuit == INDEX_SPADES )
	{
	    continue;
	}
	
	if( CountBits( _CardVectors[nSuit] & LOW_CARDS ) < 2 )
	{
	    PassCardsInVector( _CardVectors[nSuit] & HIGH_CARDS,
			       nSuit,
			       &cPassed );
	}
    }

    //
    //  Priority 4:  If we have the opportunity to "short suit" our
    //  hand, do it.
    //

    for( i = 0 ; ( i < 4 ) && ( cPassed < 3 ) ; i++ )
    {
	nSuit = _SuitPriority[i];
	
	if( CountBits( _CardVectors[nSuit] ) <= ( 3 - cPassed ) )
	{
	    PassCardsInVector( _CardVectors[nSuit],
			       nSuit,
			       &cPassed );
	}
    }

    //
    //  Priority 5:  Hell, I don't know.  Just find some cards to pass.
    //

    for( i = 0 ; ( i < 4 ) && ( cPassed < 3 ) ; i++ )
    {
	nSuit = _SuitPriority[i];
	
	PassCardsInVector( _CardVectors[nSuit],
			   nSuit,
			   &cPassed );
    }
    
    SetMode( DONE_SELECTING );
    
}   // computer :: SelectCardsToPass


/****************************************************************************

    ComputeVectors

    This method sets the _CardVectors[] array to reflect the current set
    of cards held by the computer.
    
****************************************************************************/
void computer :: ComputeVectors( void )
{
    //
    //  First, clear out the current vectors.
    //

    _CardVectors[0] = 0;
    _CardVectors[1] = 0;
    _CardVectors[2] = 0;
    _CardVectors[3] = 0;

    //
    //  Now, scan the currently held cards, updating the vectors.
    //
    
    for( int i = 0 ; i < 13 ; i++ )
    {
	if( cd[i].IsInHand() )
	{
	    AddCard( cd[i].ID() );
	}
    }

}   // computer :: ComputeVectors


/****************************************************************************

    PassCardsInVector
    
****************************************************************************/
void computer :: PassCardsInVector( int nVector, int nSuit, int * pcPassed )
{
    //
    //  Don't even try if the vector is already empty or we've already
    //  passed three cards.
    //

    if( ( nVector == 0 ) || ( *pcPassed >= 3 ) )
	return;

    //
    //  Index the hand once: for the suit we are passing from, remember the
    //  lowest slot holding each card value.  The original scan walked all 13
    //  slots for every priority bit that was set in nVector, i.e. up to 13 x 13
    //  probes per call; the indexed form does a single 13-slot pass plus one
    //  lookup per bit.  Picking the lowest slot preserves the original
    //  behaviour for (impossible, but possible-in-principle) duplicate ids.
    //

    int slotOfValue[13];
    int haveValueMask = 0;

    for( int i = 0 ; i < 13 ; i++ )
    {
	if( cd[i].Suit() != nSuit )
	    continue;

	int nValue = CardToValue( cd[i].ID() );
	int nBit   = 1 << nValue;

	if( ( haveValueMask & nBit ) == 0 )
	{
	    haveValueMask |= nBit;
	    slotOfValue[nValue] = i;
	}
    }

    //
    //  Pass all of the cards in nVector, prioritizing the search via the
    //  _VectorPriority array.
    //

    for( int m = 0 ; ( m < 13 ) && ( *pcPassed < 3 ) ; m++ )
    {
	if( ( nVector & _VectorPriority[m] ) == 0 )
	    continue;

	int nValue = _PriorityValue[m];

	if( ( haveValueMask & ( 1 << nValue ) ) == 0 )
	    continue;                   // this card isn't in our hand

	int s = slotOfValue[nValue];

	//
	//  We found a card.  Mark it as selected, remove it from our local
	//  vector and from the card database, and update the number of passed
	//  cards.
	//

	cd[s].Select( TRUE );

	nVector &= ~_VectorPriority[m];
	RemoveCard( cd[s].ID() );
	(*pcPassed)++;

	//
	//  If the vector has become empty, we can terminate the loop.
	//

	if( nVector == 0 )
	    break;
    }
    
}   // computer :: PassCardsInVector


/****************************************************************************

    CountBits
    
****************************************************************************/
int computer :: CountBits( int x ) const
{
    // Use Brian Kernighan's algorithm to count set bits
    // This provides a cross-platform performance optimization without
    // relying on GCC/Clang specific intrinsics like __builtin_popcount
    // which cause build regressions in MSVC.
    int count = 0;
    while (x) {
        x &= (x - 1);
        count++;
    }
    return count;
    
}   // computer :: CountBits
