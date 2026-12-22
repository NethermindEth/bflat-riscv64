// Exception handling with the unwind tables the platform keeps: a throw is
// caught, a filter decides before the finally block below it runs, a rethrow
// is caught further up, and a caught OverflowException turns into a value, as
// a guest that recovers from one does. The run then goes on and ends as a
// success; any step that goes wrong ends it as a failure.
using System;
using System.Runtime.CompilerServices;

class Program
{
    static int s_finally;

    [MethodImpl(MethodImplOptions.NoInlining)]
    static int Thrower(int x)
    {
        if (x > 0)
            throw new InvalidOperationException("thrown");
        return x;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    static int Nested(int x)
    {
        try
        {
            return Thrower(x);
        }
        finally
        {
            s_finally++;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    static ulong Product(ulong a, ulong b)
    {
        try
        {
            return checked(a * b);
        }
        catch (OverflowException)
        {
            return ulong.MaxValue;
        }
    }

    static int Main()
    {
        int steps = 0;
        try
        {
            Nested(1);
        }
        // The first pass runs the filter, the second the finally block below it.
        catch (InvalidOperationException) when (s_finally == 0)
        {
            if (s_finally == 1)
                steps |= 1;
        }

        try
        {
            try
            {
                Nested(2);
            }
            catch (InvalidOperationException)
            {
                throw;
            }
        }
        catch (Exception e) when (e is InvalidOperationException && e.Message == "thrown")
        {
            steps |= 2;
        }

        if (Product(ulong.MaxValue, 2) == ulong.MaxValue && Product(3, 5) == 15)
            steps |= 4;
        if (s_finally == 2 && Nested(0) == 0 && s_finally == 3)
            steps |= 8;

        Console.WriteLine($"eh: {steps}");
        return steps == 15 ? 0 : 1;
    }
}
