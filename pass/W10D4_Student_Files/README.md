## ISO 8583 - Transaction Persistence

### SQL and relational database questions

1. What is SQL injection? Explain the difference between the SQL statement and its bound parameter values, and why parameterized queries protect against this vulnerability.
It´s a malicious practice were a hacker injects comands on sql querys using entry data, and statement is a query whit separrates vales after in a `bind()`, it protects from injections, since you can analized the entry and customized the data type and how it is process

2. Explain the purpose of a primary key and a foreign key in a relational database. Give an example of how
each could be used in a transaction-processing system.
A primaryy key serves as an index for all the transaccions it can be helpfull to prevent and find duplicates, a foreign key relates to rows by a values of a query for exmaple two messages through a stan

3. A transaction requires two related database updates, but the second one fails. Explain atomicity and how COMMIT and ROLLBACK preserve a consistent result.
For the case of two data bases update, when can wait 'till both succsessfully update the valios to do a commit, but iff any of both fail, we can undo the changes with roll back

4. Two database clients read the same record and both attempt to update it. What is a lost update? Explain one
database-level method of preventing it.
Its a concurrency problem in which two diferent clients are try read and writte over a value at the same time, whe prevent this blocking the access with a `BEGIN INMEDIATELLY` query in sqlite.ggit

5. A database contains millions of transaction records. Explain how an index can speed up searches by a
transaction reference and date, and identify one cost of maintaining indexes.
Indexes al helpfull since they work as a book index and prevent of reading all the table to find a value, but it has its own cost in memory, and every time we `INSERT`, `UPDATE` o `DELETE` they need to be update too.