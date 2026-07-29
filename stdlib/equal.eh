\ TODO: write out what can be typeset
\ I don't foresee there being too many conflicts with stdlib stuff,
\ But make that decision once it's actually time.

\ This is typeset from the specification (see: references)

.Equal( s1, s2 ) 
  
  \ Compare s1 to s2.
  
  \ return: 0 if s1 != s2
  \         1 if s1 == s2

  \ s1 == s2 iff they are of equal length and each 
  \ corresponding byte is the same.
  {
    auto i, c;
    i = 0;

    while ( (c = s1{i}) && c == s2{i} ) ++i;

    return ( c == s2{i} );
  }
