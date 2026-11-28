/****************************************************************************

passcards_selftest.cpp

Equivalence + micro-benchmark harness for computer::PassCardsInVector().

The game itself is a Win32/MFC application that only builds with MSVC + the
Windows SDK (see CMakeLists.txt), so its translation units cannot be compiled
or run on a non-Windows host.  PassCardsInVector() is pure integer code with no
MFC/Win32 dependency, so this harness carries two copies of it:

    old_impl()  -- the original 13 x 13 nested scan
    new_impl()  -- the current O(hand + priorities) implementation

and asserts they produce identical results (selected slots, resulting
_CardVectors[], pass counter) over an exhaustive sweep plus millions of
pseudo-random hands, then benchmarks the two.

new_impl() must stay in sync with mshearts/computer.cpp.  CI compiles and runs
this file (see .github/workflows/ci.yml).

    g++ -O2 -std=c++17 -o passcards_selftest tools/passcards_selftest.cpp
    ./passcards_selftest

****************************************************************************/

#include <cstdio>
#include <cstring>
#include <cstdint>
#include <chrono>

// ---- constants copied from mshearts/card.h and mshearts/computer.h ---------

static const int MAXSUIT = 4;
static const int MAXSLOT = 13;
static const int EMPTY   = -1;
static const int ACE     = 0;
static const int QUEEN   = 11;
static const int KING    = 12;

static const int INDEX_CLUBS = 0, INDEX_DIAMONDS = 1,
                 INDEX_HEARTS = 2, INDEX_SPADES = 3;

#define VECTOR_ACE   0x0001
#define VECTOR_2     0x0002
#define VECTOR_3     0x0004
#define VECTOR_4     0x0008
#define VECTOR_5     0x0010
#define VECTOR_6     0x0020
#define VECTOR_7     0x0040
#define VECTOR_8     0x0080
#define VECTOR_9     0x0100
#define VECTOR_10    0x0200
#define VECTOR_JACK  0x0400
#define VECTOR_QUEEN 0x0800
#define VECTOR_KING  0x1000

static int _VectorPriority[13] =
{
    VECTOR_ACE, VECTOR_KING, VECTOR_QUEEN, VECTOR_JACK, VECTOR_10, VECTOR_9,
    VECTOR_8, VECTOR_7, VECTOR_6, VECTOR_5, VECTOR_4, VECTOR_3, VECTOR_2
};

// The card value (ACE..KING) each _VectorPriority[] entry stands for.
static int _VectorValue[13] =
{
    ACE, KING, QUEEN, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1
};

// ---- minimal model of the state the function touches -----------------------

struct Model
{
    int  id[MAXSLOT];              // card id (0..51) or EMPTY
    bool selected[MAXSLOT];        // card::state == SELECTED
    int  vectors[4];               // computer::_CardVectors[]

    int Suit(int s)  const { return id[s] % MAXSUIT; }   // matches card::Suit()
    int Value(int s) const { return id[s] / MAXSUIT; }   // matches card::Value()
    int CardToVector(int card) const { return 1 << (card / MAXSUIT); }
    int CardToVectorOfSlot(int s) const { return 1 << Value(s); }

    void AddCard(int card)    { vectors[card % MAXSUIT] |= CardToVector(card); }
    void RemoveCard(int card) { vectors[card % MAXSUIT] &= ~CardToVector(card); }

    void ComputeVectors()
    {
        vectors[0] = vectors[1] = vectors[2] = vectors[3] = 0;
        for (int i = 0; i < MAXSLOT; i++)
            if (id[i] != EMPTY)
                AddCard(id[i]);
    }
};

// ---- old_impl: verbatim copy of the original mshearts/computer.cpp ---------

static void old_impl(Model &m, int nVector, int nSuit, int *pcPassed)
{
    int tmpVector;

    if ((nVector == 0) || (*pcPassed >= 3))
        return;

    for (int p = 0; (p < 13) && (*pcPassed < 3); p++)
    {
        tmpVector = nVector & _VectorPriority[p];

        if (tmpVector == 0)
            continue;

        for (int i = 0; i < 13; i++)
        {
            if (m.Suit(i) != nSuit)
                continue;

            if ((tmpVector & m.CardToVectorOfSlot(i)) == 0)
                continue;

            m.selected[i] = true;

            nVector &= ~m.CardToVectorOfSlot(i);
            m.RemoveCard(m.id[i]);
            (*pcPassed)++;

            break;
        }

        if (nVector == 0)
            break;
    }
}

// ---- new_impl: mirror of the current mshearts/computer.cpp -----------------

static void new_impl(Model &m, int nVector, int nSuit, int *pcPassed)
{
    if ((nVector == 0) || (*pcPassed >= 3))
        return;

    // Index the hand once: card value -> lowest slot of this suit holding that
    // value (the original nested scan also settled on the lowest matching
    // slot).
    int slotOfValue[13];
    int haveValueMask = 0;

    for (int i = 0; i < MAXSLOT; i++)
    {
        if (m.Suit(i) != nSuit)
            continue;

        int v   = m.Value(i);
        int bit = 1 << v;

        if ((haveValueMask & bit) == 0)
        {
            haveValueMask |= bit;
            slotOfValue[v] = i;
        }
    }

    for (int p = 0; (p < 13) && (*pcPassed < 3); p++)
    {
        if ((nVector & _VectorPriority[p]) == 0)
            continue;

        int v = _VectorValue[p];

        if ((haveValueMask & (1 << v)) == 0)
            continue;                       // card not in hand

        int s = slotOfValue[v];

        m.selected[s] = true;

        nVector &= ~_VectorPriority[p];
        m.RemoveCard(m.id[s]);
        (*pcPassed)++;

        if (nVector == 0)
            break;
    }
}

// ---- equivalence checking -------------------------------------------------

static uint64_t g_rng = 0x9E3779B97F4A7C15ull;

static uint32_t nextRandom()
{
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 7;
    g_rng ^= g_rng << 17;
    return (uint32_t)(g_rng >> 32);
}

static int g_cases = 0, g_failures = 0;

static void check(const Model &base, int nVector, int nSuit, int cPassed,
                  const char *what)
{
    Model a = base, b = base;
    int   pa = cPassed, pb = cPassed;

    old_impl(a, nVector, nSuit, &pa);
    new_impl(b, nVector, nSuit, &pb);

    g_cases++;

    bool same = (pa == pb)
             && memcmp(a.selected, b.selected, sizeof(a.selected)) == 0
             && memcmp(a.vectors, b.vectors, sizeof(a.vectors)) == 0;

    if (!same)
    {
        if (g_failures < 5)
        {
            printf("MISMATCH (%s) nSuit=%d nVector=0x%03X cPassed=%d\n  hand:",
                   what, nSuit, nVector, cPassed);
            for (int i = 0; i < MAXSLOT; i++) printf(" %d", base.id[i]);
            printf("\n  old cPassed=%d sel=", pa);
            for (int i = 0; i < MAXSLOT; i++) printf("%d", a.selected[i] ? 1 : 0);
            printf("  new cPassed=%d sel=", pb);
            for (int i = 0; i < MAXSLOT; i++) printf("%d", b.selected[i] ? 1 : 0);
            printf("\n");
        }
        g_failures++;
    }
}

static Model randomHand(int cardsWanted)
{
    Model m;
    for (int i = 0; i < MAXSLOT; i++) { m.id[i] = EMPTY; m.selected[i] = false; }

    int deck[52];
    for (int i = 0; i < 52; i++) deck[i] = i;
    for (int i = 51; i > 0; i--)
    {
        int j = (int)(nextRandom() % (uint32_t)(i + 1));
        int t = deck[i]; deck[i] = deck[j]; deck[j] = t;
    }
    for (int i = 0; i < cardsWanted; i++) m.id[i] = deck[i];

    m.ComputeVectors();
    return m;
}

static Model emptyHand()
{
    Model m;
    for (int i = 0; i < MAXSLOT; i++) { m.id[i] = EMPTY; m.selected[i] = false; }
    m.ComputeVectors();
    return m;
}

int main()
{
    // 0. Guard against the two priority tables drifting apart: _VectorValue[m]
    //    must be the value whose vector bit is _VectorPriority[m], otherwise
    //    the rewrite is wrong even though it is self-consistent.
    for (int m = 0; m < 13; m++)
    {
        if (_VectorPriority[m] != (1 << _VectorValue[m]))
        {
            printf("TABLE MISMATCH at m=%d: _VectorPriority=0x%03X, "
                   "_VectorValue=%d -> bit 0x%03X\n",
                   m, _VectorPriority[m], _VectorValue[m],
                   1 << _VectorValue[m]);
            g_failures++;
        }
    }
    if (g_failures == 0)
        printf("priority tables consistent (13 entries)\n");

    // 1. Exhaustive: one card of every value/suit in every slot, with and
    //    without a companion card, all pass counts, single- and multi-bit
    //    vectors (including bits belonging to another suit).
    for (int slot = 0; slot < MAXSLOT; slot++)
      for (int suit = 0; suit < MAXSUIT; suit++)
        for (int value = 0; value <= KING; value++)
          for (int extra = -1; extra <= 1; extra++)
            for (int p = 0; p < 4; p++)
            {
                Model m = emptyHand();
                m.id[slot] = value * MAXSUIT + suit;
                if (extra >= 0)
                    m.id[(slot + 1 + extra) % MAXSLOT] =
                        ((value + 1) % 13) * MAXSUIT + suit;
                m.ComputeVectors();

                check(m, m.vectors[suit], suit, p, "single-card");
                check(m, m.vectors[suit] | m.vectors[(suit + 1) % MAXSUIT],
                      suit, p, "mixed-vector");
                check(m, 0, suit, p, "empty-vector");
                check(m, m.vectors[suit], suit, 3, "already-passed");
            }

    // 2. Duplicate cards: the original scan picks the lowest matching slot.
    for (int a = 0; a < MAXSLOT; a++)
      for (int b = a; b < MAXSLOT; b++)
      {
          Model m = emptyHand();
          m.id[a] = 5 * MAXSUIT + INDEX_HEARTS;
          m.id[b] = 5 * MAXSUIT + INDEX_HEARTS;
          m.ComputeVectors();
          check(m, m.vectors[INDEX_HEARTS], INDEX_HEARTS, 0, "duplicate-ids");
      }

    // 3. Whole deck of 13 cards (all four suits present), every suit, every
    //    mask of the suit vector, plus hands of every size.
    for (int trial = 0; trial < 20000; trial++)
    {
        Model m = randomHand(MAXSLOT);
        for (int suit = 0; suit < MAXSUIT; suit++)
            for (int mask = 0; mask < (1 << 13); mask += 37)
                check(m, m.vectors[suit] & mask, suit, trial % 3, "random-masked");
    }

    for (int cards = 0; cards <= MAXSLOT; cards++)
        for (int trial = 0; trial < 500; trial++)
        {
            Model m = randomHand(cards);
            for (int suit = 0; suit < MAXSUIT; suit++)
                check(m, m.vectors[suit], suit, 0, "random-hand-size");
        }

    printf("equivalence: %d cases, %d failures\n", g_cases, g_failures);

    // 4. Micro-benchmark.  Each iteration works on a fresh copy of the same
    //    13-card hand so both variants and the copy-only baseline see
    //    identical input; the copy cost is subtracted out.
    {
        const int iterations = 3000000;
        Model hand = randomHand(MAXSLOT);
        int rv = hand.vectors[INDEX_SPADES];
        volatile int sink = 0;

        for (int which = 0; which < 3; which++)
        {
            auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < iterations; i++)
            {
                Model copy = hand;
                int passed = 0;
                if (which == 1)      old_impl(copy, rv, INDEX_SPADES, &passed);
                else if (which == 2) new_impl(copy, rv, INDEX_SPADES, &passed);
                sink += passed;
            }
            auto t1 = std::chrono::steady_clock::now();

            double ns = std::chrono::duration<double, std::nano>(t1 - t0).count()
                        / iterations;
            const char *name = which == 0 ? "copy-only" : which == 1 ? "old" : "new";
            printf("bench %-9s %7.2f ns/iteration\n", name, ns);
        }
    }

    return g_failures == 0 ? 0 : 1;
}
